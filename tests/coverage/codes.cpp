// tests/coverage/codes.cpp - pyco-script-coverage-codes, the coverage preset's tool (plans/003 10 R5): the VM's count
// of each row's dispatches, as each process of the coverage run wrote it at exit (test.cpp, PYCO_SCRIPT_CODE_COUNTS),
// summed over the files named on its command line, and every row of the opcode table no process dispatched, named;
// `string_call`'s built-ins likewise, and each parser by each type of its kind (005-data 10 R5, R10). It fails on a
// file it cannot read or a row the table does not have, and (AQ330, 005-10-2) on any row, built-in or parser's type
// that no process dispatched, after naming them: the coverage run's suites name a case for each row the fuzzes may
// miss, so a row undispatched is a case lost or a row no program reaches, never a draw of the generator's.
//
// With `--programs=<file>` (005/11 R4), the generator's own reach: each name's count of the generated programs that
// dispatched it, counted inside its process (generator_tests.cpp, `<counts file>.programs`). It fails when that run
// had fewer than GENERATED_PROGRAMS_LEAST programs, and on a name fewer than REACHED_LEAST programs dispatched unless
// `--unreached=<file>` lists it with its reason (a line `<name> <reason>`, `#` a comment), and on a listed name that
// names nothing; it prints the names under THIN_UNDER as thin, and each listed name with its count and reason.
//
// With `--compile-time-unreached=<file>` beside it (006/04 R25, 006/05 R1), the compile-time VM's, whose lines in both
// files are `compile_time.<name>`: the generated programs whose constants dispatched each name, by the same floors. A
// name fewer than REACHED_LEAST programs dispatched fails unless the file lists it, its reason marked (R11): `none:`,
// no source reaches it at compile time, so it fails when any process dispatched it, or `gap:`, the generator does not
// draw it, so it fails when no process did. A listed name that REACHED_LEAST programs dispatched fails as stale.
//
//   pyco-script-coverage-codes [--programs=<file> --unreached=<file> [--compile-time-unreached=<file>]]
//                              <counts file>...
//   pyco-script-coverage-codes --self-test   (both reaches on files it plants, each rule broken once and refused)

#include <pyco-script/src/bytecode/bytecode.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

using namespace pyco_script;

constexpr uint32_t _ROWS_MOST = 512; // two pages of 256 codes
// R4's figures (the auditor's ruling on 005-11's reading): the run the reading found 22 rows at none over (3,000
// programs of six seeds' 500), the floor under which a name fails unless listed, and the line under which it is thin.
constexpr uint32_t GENERATED_PROGRAMS_LEAST = 3000;
constexpr uint64_t REACHED_LEAST = 5;
constexpr uint64_t THIN_UNDER = 10;
constexpr uint32_t _LISTED_MOST = 512;

// The row of the table named `name`; false when none is.
static bool _row_named(const char *name, uint32_t *row)
{
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        core::string_view_t known = bytecode::opcode_info(static_cast<bytecode::opcode_t>(index)).name;
        if (known.length == strlen(name) && memcmp(known.data, name, known.length) == 0)
        {
            *row = index;
            return true;
        }
    }
    return false;
}

// The `string_call` built-in a line names, `string_call.<built-in>` (005-data 10 R5); false when it names none.
static bool _built_in_named(const char *name, uint32_t *code)
{
    const char *prefix = "string_call.";
    if (strncmp(name, prefix, strlen(prefix)) != 0)
    {
        return false;
    }
    for (uint32_t index = 0; index < bytecode::BUILT_IN_COUNT; index++)
    {
        core::string_view_t built_in = bytecode::built_in_name(static_cast<bytecode::built_in_t>(index));
        if (strlen(name + strlen(prefix)) == built_in.length && memcmp(name + strlen(prefix), built_in.data, built_in.length) == 0)
        {
            *code = index;
            return true;
        }
    }
    return false;
}

// The parser and type a line names, `string_call.parse_int.int8` (10-2, R10), as an index into the parse counts:
// `parse_int`'s at its type, `parse_float`'s at TYPE_COUNT plus its; false when it names none of a parser's kind.
static bool _parse_named(const char *name, uint32_t *index)
{
    const char *const prefixes[2] = {"string_call.parse_int.", "string_call.parse_float."};
    for (uint32_t parser = 0; parser < 2; parser++)
    {
        if (strncmp(name, prefixes[parser], strlen(prefixes[parser])) != 0)
        {
            continue;
        }
        const char *type = name + strlen(prefixes[parser]);
        for (uint32_t code = 0; code < bytecode::TYPE_COUNT; code++)
        {
            bytecode::type_t candidate = static_cast<bytecode::type_t>(code);
            core::string_view_t known = bytecode::type_name(candidate);
            bool kind = parser == 0 ? bytecode::is_integer(candidate) : bytecode::is_float(candidate);
            if (kind && strlen(type) == known.length && memcmp(type, known.data, known.length) == 0)
            {
                *index = parser * bytecode::TYPE_COUNT + code;
                return true;
            }
        }
    }
    return false;
}

static bool _known(const char *name);
static uint32_t _name_place(const char *name);
static bool _place_name(uint32_t place, char *name, size_t size);

// The prefix of a line the compile-time VM's counts give (plans/006-abstraction 04 R25), test.cpp's.
static const char *const _COMPILE_TIME = "compile_time.";
// Every name's place, rows, built-ins and parsers' types: the compile-time VM's counts are kept by it.
constexpr uint32_t _PLACES = _ROWS_MOST + bytecode::BUILT_IN_COUNT + 2 * bytecode::TYPE_COUNT;

// Adds one file's counts into `counts`, `built_ins` and `parses`, and the compile-time VM's, `compile_time.<name>`,
// into `compiled` by each name's place; false, with why, when it cannot be read or names a row, a built-in or a
// parser's type the table lacks.
static bool _add_file(const char *path, uint64_t *counts, uint64_t *built_ins, uint64_t *parses, uint64_t *compiled)
{
    FILE *file = fopen(path, "r");
    if (!file)
    {
        fprintf(stderr, "pyco-script-coverage-codes: %s cannot be read\n", path);
        return false;
    }
    char line[256];
    bool kept = true;
    while (kept && fgets(line, sizeof(line), file))
    {
        char name[128];
        unsigned long long count = 0;
        uint32_t row = 0;
        uint32_t code = 0;
        uint32_t parsed = 0;
        bool read = sscanf(line, "%127s %llu", name, &count) == 2;
        if (read && strncmp(name, _COMPILE_TIME, strlen(_COMPILE_TIME)) == 0)
        {
            const char *named = name + strlen(_COMPILE_TIME);
            kept = _known(named);
            if (kept)
            {
                compiled[_name_place(named)] += count;
            }
            else
            {
                fprintf(stderr, "pyco-script-coverage-codes: %s: a line naming no row of the table: %s", path, line);
            }
            continue;
        }
        bool parse = read && _parse_named(name, &parsed);
        bool built_in = read && !parse && _built_in_named(name, &code);
        kept = read && (parse || built_in || _row_named(name, &row));
        if (kept)
        {
            (parse ? parses[parsed] : built_in ? built_ins[code] : counts[row]) += count;
        }
        else
        {
            fprintf(stderr, "pyco-script-coverage-codes: %s: a line naming no row of the table: %s", path, line);
        }
    }
    fclose(file);
    return kept;
}

// Whether `name` is a row's, a built-in's or a parser type's, as a counts file names them.
static bool _known(const char *name)
{
    uint32_t found = 0;
    return _parse_named(name, &found) || _built_in_named(name, &found) || _row_named(name, &found);
}

// A name's place among every row, built-in and parser's type, rows first, so a file's names can be held whole.
static uint32_t _name_place(const char *name)
{
    uint32_t found = 0;
    if (_parse_named(name, &found))
    {
        return _ROWS_MOST + bytecode::BUILT_IN_COUNT + found;
    }
    if (_built_in_named(name, &found))
    {
        return _ROWS_MOST + found;
    }
    PYCO_SCRIPT_UNUSED(_row_named(name, &found));
    return found;
}

// How many names a whole programs file holds: every row of the table, every built-in, and each parser's types.
static uint32_t _names_whole()
{
    uint32_t parsed = 0;
    for (uint32_t code = 0; code < bytecode::TYPE_COUNT; code++)
    {
        bytecode::type_t type = static_cast<bytecode::type_t>(code);
        parsed += (bytecode::is_integer(type) ? 1 : 0) + (bytecode::is_float(type) ? 1 : 0);
    }
    return bytecode::opcode_count() + bytecode::BUILT_IN_COUNT + parsed;
}

// A place's name, as a counts file writes it, into `name`; false at a place no name has.
static bool _place_name(uint32_t place, char *name, size_t size)
{
    if (place < _ROWS_MOST)
    {
        if (place >= bytecode::opcode_count())
        {
            return false;
        }
        core::string_view_t known = bytecode::opcode_info(static_cast<bytecode::opcode_t>(place)).name;
        snprintf(name, size, "%.*s", static_cast<int>(known.length), known.data);
        return true;
    }
    if (place < _ROWS_MOST + bytecode::BUILT_IN_COUNT)
    {
        core::string_view_t known = bytecode::built_in_name(static_cast<bytecode::built_in_t>(place - _ROWS_MOST));
        snprintf(name, size, "string_call.%.*s", static_cast<int>(known.length), known.data);
        return true;
    }
    uint32_t at = place - _ROWS_MOST - bytecode::BUILT_IN_COUNT;
    bool floats = at >= bytecode::TYPE_COUNT;
    bytecode::type_t type = static_cast<bytecode::type_t>(at % bytecode::TYPE_COUNT);
    if (at >= 2 * bytecode::TYPE_COUNT || !(floats ? bytecode::is_float(type) : bytecode::is_integer(type)))
    {
        return false;
    }
    core::string_view_t known = bytecode::type_name(type);
    snprintf(name, size, "string_call.%s.%.*s", floats ? "parse_float" : "parse_int", static_cast<int>(known.length), known.data);
    return true;
}

// How a reason of the compile-time VM's list is marked (006/05 R11).
enum class _mark_t : uint8_t
{
    unmarked, // the generator's own list, whose reasons carry no mark
    none,     // no source reaches the name at compile time: no process may dispatch it
    gap,      // the generator does not draw it: some process must dispatch it
};

// A name a list holds, with its reason.
struct _listed_t
{
    char name[128];
    char reason[256];
    uint32_t place;
    _mark_t mark;
};

struct _list_t
{
    const char *path;
    _listed_t names[_LISTED_MOST];
    uint32_t count;
};

// Reads a list, a line `<name> <reason>` each, `#` a comment, into `list`; a `marked` list's reasons each begin with
// `none:` or `gap:`. False when the run fails it, each failure printed.
static bool _read_list(const char *path, bool marked, _list_t *list)
{
    list->path = path;
    list->count = 0;
    FILE *file = fopen(path, "r");
    if (!file)
    {
        printf("pyco-script-coverage-codes: FAILED: %s cannot be read\n", path);
        return false;
    }
    bool whole = true;
    char line[512];
    while (fgets(line, sizeof(line), file))
    {
        char name[128];
        int consumed = 0;
        if (line[0] == '#' || sscanf(line, "%127s %n", name, &consumed) != 1)
        {
            continue;
        }
        const char *reason = line + consumed;
        _mark_t mark = !marked ? _mark_t::unmarked : strncmp(reason, "none:", 5) == 0 ? _mark_t::none : strncmp(reason, "gap:", 4) == 0 ? _mark_t::gap : _mark_t::unmarked;
        const char *why = list->count == _LISTED_MOST ? "past the most it may" : !_known(name) ? "which names no row, built-in or parser's type" : marked && mark == _mark_t::unmarked ? "its reason marked neither `none:` nor `gap:`" : nullptr;
        for (uint32_t at = 0; at < list->count && why == nullptr; at++)
        {
            why = strcmp(list->names[at].name, name) == 0 ? "which it lists above" : nullptr;
        }
        if (why != nullptr)
        {
            printf("pyco-script-coverage-codes: FAILED: %s lists %s, %s\n", path, name, why);
            whole = false;
            continue;
        }
        _listed_t *entry = &list->names[list->count++];
        snprintf(entry->name, sizeof(entry->name), "%s", name);
        snprintf(entry->reason, sizeof(entry->reason), "%s", reason);
        entry->reason[strcspn(entry->reason, "\n")] = 0;
        entry->place = _name_place(name);
        entry->mark = mark;
    }
    fclose(file);
    return whole;
}

// The entry `list` holds for a place, null when it holds none.
static const _listed_t *_listed_at(const _list_t &list, uint32_t place)
{
    for (uint32_t at = 0; at < list.count; at++)
    {
        if (list.names[at].place == place)
        {
            return &list.names[at];
        }
    }
    return nullptr;
}

// The generator's programs file: how many programs its run gave, and how many of them dispatched each name, by its
// place, on the run's VM and on the compile-time VM.
struct _programs_t
{
    unsigned long long inputs;
    uint64_t run[_PLACES];
    uint64_t compiled[_PLACES];
};

// Reads the programs file at `path`; false when it cannot be read, its run gave too few programs, or it is not whole:
// every name once for each VM (AQ351), so a writer that drops one VM's counts fails here. Each failure is printed.
static bool _read_programs(const char *path, _programs_t *programs)
{
    memset(programs, 0, sizeof(*programs));
    char line[512];
    FILE *file = fopen(path, "r");
    if (!file || !fgets(line, sizeof(line), file) || sscanf(line, "programs %llu", &programs->inputs) != 1)
    {
        printf("pyco-script-coverage-codes: FAILED: %s cannot be read as the generator's programs\n", path);
        if (file)
        {
            fclose(file);
        }
        return false;
    }
    bool whole = true;
    if (programs->inputs < GENERATED_PROGRAMS_LEAST)
    {
        printf("pyco-script-coverage-codes: FAILED: the generator's run gave %llu programs, under the %u R4 counts over\n", programs->inputs, GENERATED_PROGRAMS_LEAST);
        whole = false;
    }
    static bool named[2][_PLACES];
    memset(named, 0, sizeof(named));
    uint32_t names[2] = {};
    while (fgets(line, sizeof(line), file))
    {
        char name[160];
        unsigned long long count = 0;
        bool read = sscanf(line, "%159s %llu", name, &count) == 2;
        uint32_t object = read && strncmp(name, _COMPILE_TIME, strlen(_COMPILE_TIME)) == 0 ? 1 : 0;
        const char *known = name + (object == 1 ? strlen(_COMPILE_TIME) : 0);
        if (!read || !_known(known))
        {
            printf("pyco-script-coverage-codes: FAILED: %s: a line naming no row of the table: %s", path, line);
            whole = false;
            continue;
        }
        uint32_t place = _name_place(known);
        if (named[object][place])
        {
            printf("pyco-script-coverage-codes: FAILED: %s names %s twice\n", path, name);
            whole = false;
            continue;
        }
        named[object][place] = true;
        names[object]++;
        (object == 1 ? programs->compiled : programs->run)[place] = count;
    }
    fclose(file);
    for (uint32_t object = 0; object < 2; object++)
    {
        if (names[object] != _names_whole())
        {
            printf("pyco-script-coverage-codes: FAILED: %s holds %u names of the %s VM's %u rows, built-ins and parsers' types; a whole file holds each%s\n", path, names[object], object == 0 ? "run's" : "compile-time", _names_whole(),
                   object == 1 && names[object] == 0 ? " (the generator's run counted no compile-time dispatch)" : "");
            whole = false;
        }
    }
    return whole;
}

// The names under THIN_UNDER of a run's programs, printed on one line, each marked by whether `list` holds it.
static void _print_thin(const char *what, unsigned long long inputs, const uint64_t *programs, const _list_t &list)
{
    printf("pyco-script-coverage-codes: %s (under %llu of the generator's %llu programs):", what, static_cast<unsigned long long>(THIN_UNDER), inputs);
    char name[128];
    for (uint32_t place = 0; place < _PLACES; place++)
    {
        if (programs[place] < THIN_UNDER && _place_name(place, name, sizeof(name)))
        {
            printf(" %s %llu%s", name, static_cast<unsigned long long>(programs[place]), _listed_at(list, place) != nullptr ? " (listed)" : programs[place] < REACHED_LEAST ? " (UNLISTED)" : "");
        }
    }
    printf("\n");
}

// How many names fewer than REACHED_LEAST programs dispatched and `list` does not hold.
static uint32_t _short_of(const uint64_t *programs, const _list_t &list)
{
    uint32_t short_of = 0;
    char name[128];
    for (uint32_t place = 0; place < _PLACES; place++)
    {
        short_of += programs[place] < REACHED_LEAST && _place_name(place, name, sizeof(name)) && _listed_at(list, place) == nullptr ? 1 : 0;
    }
    return short_of;
}

// R4: the run's VM over the generator's programs, against its list; false when the run fails it, each failure printed.
static bool _generator_reach(const _programs_t &programs, const char *unreached_path)
{
    static _list_t list;
    bool whole = _read_list(unreached_path, false, &list);
    _print_thin("the generator's thin names", programs.inputs, programs.run, list);
    for (uint32_t at = 0; at < list.count; at++)
    {
        printf("pyco-script-coverage-codes: listed: %s: %s\n", list.names[at].name, list.names[at].reason);
    }
    uint32_t short_of = _short_of(programs.run, list);
    if (short_of > 0)
    {
        printf("pyco-script-coverage-codes: FAILED: %u name(s) dispatched by fewer than %llu of the generator's programs and not listed (R4)\n", short_of, static_cast<unsigned long long>(REACHED_LEAST));
    }
    printf("pyco-script-coverage-codes: the generator's %llu programs over %u names: %u listed, %u short of %llu unlisted\n", programs.inputs, _names_whole(), list.count, short_of, static_cast<unsigned long long>(REACHED_LEAST));
    return whole && short_of == 0;
}

// 006/05 R1: the compile-time VM over the generator's programs, against its list, each reason held as it is marked
// (R11), by `compiled`, what every process of the run dispatched; false when the run fails it, each failure printed.
static bool _compile_time_reach(const _programs_t &programs, const uint64_t *compiled, const char *compile_time_path)
{
    static _list_t list;
    bool whole = _read_list(compile_time_path, true, &list);
    _print_thin("the compile-time VM's thin names", programs.inputs, programs.compiled, list);
    uint32_t gaps = 0;
    for (uint32_t at = 0; at < list.count; at++)
    {
        const _listed_t &entry = list.names[at];
        uint64_t dispatched = compiled[entry.place];
        uint64_t drawn = programs.compiled[entry.place];
        gaps += entry.mark == _mark_t::gap ? 1 : 0;
        const char *why = nullptr;
        if (drawn >= REACHED_LEAST)
        {
            why = "which the generator's programs reach: stale";
        }
        else if (entry.mark == _mark_t::none && dispatched > 0)
        {
            why = "which a process dispatched, so it is a gap or reached";
        }
        else if (entry.mark == _mark_t::gap && dispatched == 0)
        {
            why = "which no process dispatched, so it needs a case or is out of reach";
        }
        printf("pyco-script-coverage-codes: %s%s: %s: %s (%llu programs, %llu dispatches over every process)\n", why != nullptr ? "FAILED: " : "", compile_time_path, entry.name, why != nullptr ? why : entry.reason, static_cast<unsigned long long>(drawn),
               static_cast<unsigned long long>(dispatched));
        whole = whole && why == nullptr;
    }
    uint32_t short_of = _short_of(programs.compiled, list);
    if (short_of > 0)
    {
        printf("pyco-script-coverage-codes: FAILED: %u name(s) the compile-time VM dispatched for fewer than %llu of the generator's programs, which %s does not list\n", short_of, static_cast<unsigned long long>(REACHED_LEAST), compile_time_path);
    }
    printf("pyco-script-coverage-codes: the compile-time VM over the generator's %llu programs, %u names: %u listed as out of reach, %u as gaps, %u short of %llu unlisted\n", programs.inputs, _names_whole(), list.count - gaps, gaps, short_of,
           static_cast<unsigned long long>(REACHED_LEAST));
    return whole && short_of == 0;
}

// Writes `text` to `path`; false when it can't.
static bool _plant(const char *path, const char *text)
{
    FILE *file = fopen(path, "w");
    bool written = file != nullptr && fputs(text, file) >= 0;
    return file != nullptr && fclose(file) == 0 && written;
}

// A programs file to plant: its run's programs, a name left out (null for none, as the file writes it), whether it
// holds the compile-time VM's names, and how many programs' constants dispatched `add_int8` there.
struct _planted_t
{
    uint32_t programs;
    const char *dropped;
    bool compile_time;
    uint32_t compiled;
};

// Writes a programs file naming every row, built-in and parser's type for each VM, but as `planted` says: on the run's
// VM `add_int8` at 2 programs, `add_int16` at 9 and every other at 400; on the compile-time VM `add_int8` as `planted`
// gives it and every other at 400. False when it can't.
static bool _plant_programs(const char *path, const _planted_t &planted)
{
    static char text[131072];
    size_t used = static_cast<size_t>(snprintf(text, sizeof(text), "programs %u\n", planted.programs));
    char known[128];
    char name[160];
    for (uint32_t object = 0; object < (planted.compile_time ? 2u : 1u); object++)
    {
        for (uint32_t place = 0; place < _PLACES; place++)
        {
            if (!_place_name(place, known, sizeof(known)))
            {
                continue;
            }
            snprintf(name, sizeof(name), "%s%s", object == 1 ? _COMPILE_TIME : "", known);
            if ((planted.dropped != nullptr && strcmp(name, planted.dropped) == 0) || used >= sizeof(text))
            {
                continue;
            }
            uint32_t count = strcmp(known, "add_int8") == 0 ? (object == 1 ? planted.compiled : 2) : object == 0 && strcmp(known, "add_int16") == 0 ? 9 : 400;
            used += static_cast<size_t>(snprintf(text + used, sizeof(text) - used, "%s %u\n", name, count));
        }
    }
    return used < sizeof(text) && _plant(path, text);
}

// One case of the self-test: a list held against a programs file, and whether the run must pass it. `dispatched` is
// what every process of the run dispatched `add_int8` on the compile-time VM, every other name once.
struct _reach_case_t
{
    const char *what;
    bool compile_time;
    _planted_t planted;
    uint64_t dispatched;
    const char *list;
    bool passes;
};

// `--self-test`: a counts file's `compile_time.` line read into the compile-time VM's counts alone (R25), and every
// case below, each breaking one rule of R4's or of R1's and R11's, or none. Its files go to TMPDIR, removed after.
static int _self_test()
{
    const char *directory = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    char planted[1024];
    char listed[1024];
    snprintf(planted, sizeof(planted), "%s/pyco-script-coverage-codes-planted-%d.txt", directory, static_cast<int>(getpid()));
    snprintf(listed, sizeof(listed), "%s/pyco-script-coverage-codes-listed-%d.txt", directory, static_cast<int>(getpid()));
    int failed = 0;
    static uint64_t counts[_ROWS_MOST] = {};
    static uint64_t built_ins[bytecode::BUILT_IN_COUNT] = {};
    static uint64_t parses[2 * bytecode::TYPE_COUNT] = {};
    static uint64_t compiled[_PLACES] = {};
    uint32_t add_int8 = _name_place("add_int8");
    uint32_t add_int16 = _name_place("add_int16");
    if (!_plant(planted, "add_int16 5\ncompile_time.add_int16 3\n") || !_add_file(planted, counts, built_ins, parses, compiled) || compiled[add_int16] != 3 || counts[add_int16] != 5 || compiled[add_int8] != 0)
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a `compile_time.` line must count for the compile-time VM alone\n");
        failed = 1;
    }
    const char *const none = "# nothing listed\n";
    const char *const reason = "add_int8 a reason\n";
    const char *const gap = "add_int8 gap: a reason\n";
    const char *const out_of_reach = "add_int8 none: a reason\n";
    const _reach_case_t cases[] = {
        {"a name at 2 of 3000 programs, unlisted", false, {3000, nullptr, true, 400}, 1, none, false},
        {"a name at 2 of 3000 programs, listed", false, {3000, nullptr, true, 400}, 1, reason, true},
        {"a run of 100 programs", false, {100, nullptr, true, 400}, 1, reason, false},
        {"a list naming no row", false, {3000, nullptr, true, 400}, 1, "add_int8 a reason\nno_such_row a reason\n", false},
        {"a programs file short of its run VM's last name (AQ351)", false, {3000, "string_call.parse_float.float64", true, 400}, 1, reason, false},
        {"a programs file with no compile-time name", false, {3000, nullptr, false, 0}, 1, reason, false},
        {"a programs file short of one compile-time name", false, {3000, "compile_time.add_int32", true, 400}, 1, reason, false},
        {"a compile-time name at 5 programs, unlisted", true, {3000, nullptr, true, 5}, 7, none, true},
        {"a compile-time name at 4 programs, unlisted", true, {3000, nullptr, true, 4}, 7, none, false},
        {"a compile-time name at 4 programs, listed as a gap", true, {3000, nullptr, true, 4}, 7, gap, true},
        {"a compile-time name at 5 programs, listed as a gap", true, {3000, nullptr, true, 5}, 7, gap, false},
        {"a compile-time name at 5 programs, listed as out of reach", true, {3000, nullptr, true, 5}, 0, out_of_reach, false},
        {"a name out of reach that no process dispatched", true, {3000, nullptr, true, 0}, 0, out_of_reach, true},
        {"a name out of reach that a process dispatched", true, {3000, nullptr, true, 0}, 7, out_of_reach, false},
        {"a gap no process dispatched", true, {3000, nullptr, true, 0}, 0, gap, false},
        {"a compile-time reason with no mark", true, {3000, nullptr, true, 4}, 7, reason, false},
        {"a compile-time list naming no row", true, {3000, nullptr, true, 4}, 7, "add_int8 gap: a reason\nno_such_row gap: a reason\n", false},
        {"a compile-time name listed twice", true, {3000, nullptr, true, 4}, 7, "add_int8 gap: a reason\nadd_int8 gap: another\n", false},
    };
    static _programs_t programs;
    for (const _reach_case_t &one : cases)
    {
        for (uint32_t place = 0; place < _PLACES; place++)
        {
            compiled[place] = place == add_int8 ? one.dispatched : 1;
        }
        if (!_plant_programs(planted, one.planted) || !_plant(listed, one.list))
        {
            printf("pyco-script-coverage-codes self-test: FAILED: %s could not be planted\n", one.what);
            failed = 1;
            continue;
        }
        bool passed = _read_programs(planted, &programs) && (one.compile_time ? _compile_time_reach(programs, compiled, listed) : _generator_reach(programs, listed));
        if (passed != one.passes)
        {
            printf("pyco-script-coverage-codes self-test: FAILED: %s must %s\n", one.what, one.passes ? "pass" : "fail");
            failed = 1;
        }
    }
    remove(planted);
    remove(listed);
    printf("pyco-script-coverage-codes self-test: %s\n", failed == 0 ? "passed" : "FAILED");
    return failed;
}

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--self-test") == 0)
    {
        return _self_test();
    }
    uint32_t rows = bytecode::opcode_count();
    const char *programs_path = nullptr;
    const char *unreached_path = nullptr;
    const char *compile_time_path = nullptr;
    int32_t first = 1;
    for (; first < argument_count && strncmp(arguments[first], "--", 2) == 0; first++)
    {
        if (strncmp(arguments[first], "--programs=", strlen("--programs=")) == 0)
        {
            programs_path = arguments[first] + strlen("--programs=");
        }
        else if (strncmp(arguments[first], "--unreached=", strlen("--unreached=")) == 0)
        {
            unreached_path = arguments[first] + strlen("--unreached=");
        }
        else if (strncmp(arguments[first], "--compile-time-unreached=", strlen("--compile-time-unreached=")) == 0)
        {
            compile_time_path = arguments[first] + strlen("--compile-time-unreached=");
        }
        else
        {
            first = argument_count;
        }
    }
    if (first >= argument_count || rows > _ROWS_MOST || (programs_path == nullptr) != (unreached_path == nullptr) || (compile_time_path != nullptr && programs_path == nullptr))
    {
        fprintf(stderr, "usage: pyco-script-coverage-codes [--programs=<file> --unreached=<file> [--compile-time-unreached=<file>]] <counts file>...\n");
        return 2;
    }
    uint64_t counts[_ROWS_MOST] = {};
    uint64_t built_ins[bytecode::BUILT_IN_COUNT] = {};
    uint64_t parses[2 * bytecode::TYPE_COUNT] = {};
    static uint64_t compiled[_PLACES] = {};
    for (int32_t index = first; index < argument_count; index++)
    {
        if (!_add_file(arguments[index], counts, built_ins, parses, compiled))
        {
            return 1;
        }
    }
    uint32_t dispatched = 0;
    for (uint32_t row = 0; row < rows; row++)
    {
        dispatched += counts[row] > 0 ? 1 : 0;
    }
    printf("pyco-script-coverage-codes: the VM dispatched %u of the table's %u rows, over %d processes\n", dispatched, rows, argument_count - first);
    printf("pyco-script-coverage-codes: the rows it never dispatched:");
    for (uint32_t row = 0; row < rows; row++)
    {
        if (counts[row] == 0)
        {
            core::string_view_t name = bytecode::opcode_info(static_cast<bytecode::opcode_t>(row)).name;
            printf(" %.*s", static_cast<int>(name.length), name.data);
        }
    }
    printf("%s\n", dispatched == rows ? " none" : "");
    // `string_call`'s built-ins, each a code the row's one dispatch count does not tell apart (005-data 10 R5).
    uint32_t ran = 0;
    for (uint32_t code = 0; code < bytecode::BUILT_IN_COUNT; code++)
    {
        ran += built_ins[code] > 0 ? 1 : 0;
    }
    printf("pyco-script-coverage-codes: the VM ran %u of string_call's %u built-ins; never:", ran, bytecode::BUILT_IN_COUNT);
    for (uint32_t code = 0; code < bytecode::BUILT_IN_COUNT; code++)
    {
        if (built_ins[code] == 0)
        {
            core::string_view_t name = bytecode::built_in_name(static_cast<bytecode::built_in_t>(code));
            printf(" %.*s", static_cast<int>(name.length), name.data);
        }
    }
    printf("%s\n", ran == bytecode::BUILT_IN_COUNT ? " none" : "");
    // Each parser by each type of its kind (10-2, R10).
    uint32_t kinds = 0;
    uint32_t parsed = 0;
    printf("pyco-script-coverage-codes: the parsers' types never run:");
    for (uint32_t at = 0; at < 2 * bytecode::TYPE_COUNT; at++)
    {
        bool floats = at >= bytecode::TYPE_COUNT;
        bytecode::type_t type = static_cast<bytecode::type_t>(at % bytecode::TYPE_COUNT);
        if (!(floats ? bytecode::is_float(type) : bytecode::is_integer(type)))
        {
            continue;
        }
        kinds++;
        parsed += parses[at] > 0 ? 1 : 0;
        if (parses[at] == 0)
        {
            core::string_view_t name = bytecode::type_name(type);
            printf(" %s.%.*s", floats ? "parse_float" : "parse_int", static_cast<int>(name.length), name.data);
        }
    }
    printf("%s\n", parsed == kinds ? " none" : "");
    // AQ330: every row, built-in and parser's type dispatched, or the run fails, its names above.
    bool whole = dispatched == rows && ran == bytecode::BUILT_IN_COUNT && parsed == kinds;
    if (!whole)
    {
        printf("pyco-script-coverage-codes: FAILED: %u row(s), %u built-in(s) and %u parser type(s) no process dispatched (AQ330)\n", rows - dispatched, bytecode::BUILT_IN_COUNT - ran, kinds - parsed);
    }
    // R4: the generator's own reach, when its programs file is given; and R1's (006/05), the compile-time VM's over the
    // same programs, when its list is. Both are judged, so one run prints every failure.
    static _programs_t programs;
    bool read = programs_path == nullptr || _read_programs(programs_path, &programs);
    bool reached = programs_path == nullptr || (_generator_reach(programs, unreached_path) && read);
    bool compile_time = compile_time_path == nullptr || _compile_time_reach(programs, compiled, compile_time_path);
    return !whole ? 3 : !reached ? 4 : !compile_time ? 5 : 0;
}
