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
// With `--compile-time-unreached=<file>` (plans/006-abstraction 04 R25), the compile-time VM's own counts, the lines
// `compile_time.<name>` test.cpp writes: every name it never dispatched fails unless the file lists it with the
// reason it cannot be, and a listed name it dispatched fails too.
//
//   pyco-script-coverage-codes [--programs=<file> --unreached=<file>] [--compile-time-unreached=<file>]
//                              <counts file>...
//   pyco-script-coverage-codes --self-test   (R4's check on files it plants: a thin name unlisted fails, listed passes)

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

// The names `--unreached=` lists, each with its reason.
struct _listed_t
{
    char name[128];
    char reason[256];
    bool seen; // in the programs file
};

// R4: the generator's programs file against the list; false when the run fails it, each failure printed.
static bool _generator_reach(const char *programs_path, const char *unreached_path)
{
    static _listed_t listed[_LISTED_MOST];
    uint32_t listed_count = 0;
    bool whole = true;
    FILE *file = fopen(unreached_path, "r");
    if (!file)
    {
        printf("pyco-script-coverage-codes: FAILED: %s cannot be read\n", unreached_path);
        return false;
    }
    char line[512];
    while (fgets(line, sizeof(line), file))
    {
        char name[128];
        int consumed = 0;
        if (line[0] == '#' || sscanf(line, "%127s %n", name, &consumed) != 1)
        {
            continue;
        }
        if (listed_count == _LISTED_MOST || !_known(name))
        {
            printf("pyco-script-coverage-codes: FAILED: %s lists %s, %s\n", unreached_path, name, listed_count == _LISTED_MOST ? "past the most it may" : "which names no row, built-in or parser's type");
            whole = false;
            continue;
        }
        _listed_t *entry = &listed[listed_count++];
        snprintf(entry->name, sizeof(entry->name), "%s", name);
        snprintf(entry->reason, sizeof(entry->reason), "%s", line + consumed);
        entry->reason[strcspn(entry->reason, "\n")] = 0;
        entry->seen = false;
    }
    fclose(file);
    file = fopen(programs_path, "r");
    unsigned long long programs = 0;
    if (!file || !fgets(line, sizeof(line), file) || sscanf(line, "programs %llu", &programs) != 1)
    {
        printf("pyco-script-coverage-codes: FAILED: %s cannot be read as the generator's programs\n", programs_path);
        if (file)
        {
            fclose(file);
        }
        return false;
    }
    if (programs < GENERATED_PROGRAMS_LEAST)
    {
        printf("pyco-script-coverage-codes: FAILED: the generator's run gave %llu programs, under the %u R4 counts over\n", programs, GENERATED_PROGRAMS_LEAST);
        whole = false;
    }
    uint32_t names = 0;
    uint32_t short_of = 0;
    // AQ351: each name once, so a file cut short, or one naming a name twice, is no whole file.
    static bool named[_ROWS_MOST + bytecode::BUILT_IN_COUNT + 2 * bytecode::TYPE_COUNT];
    memset(named, 0, sizeof(named));
    printf("pyco-script-coverage-codes: the generator's thin names (under %llu of its %llu programs):", static_cast<unsigned long long>(THIN_UNDER), programs);
    while (fgets(line, sizeof(line), file))
    {
        char name[128];
        unsigned long long count = 0;
        if (sscanf(line, "%127s %llu", name, &count) != 2 || !_known(name))
        {
            printf("\npyco-script-coverage-codes: FAILED: %s: a line naming no row of the table: %s", programs_path, line);
            whole = false;
            continue;
        }
        uint32_t place = _name_place(name);
        if (named[place])
        {
            printf("\npyco-script-coverage-codes: FAILED: %s names %s twice\n", programs_path, name);
            whole = false;
        }
        named[place] = true;
        names++;
        _listed_t *entry = nullptr;
        for (uint32_t at = 0; at < listed_count && entry == nullptr; at++)
        {
            entry = strcmp(listed[at].name, name) == 0 ? &listed[at] : nullptr;
        }
        if (entry != nullptr)
        {
            entry->seen = true;
        }
        if (count < THIN_UNDER)
        {
            printf(" %s %llu%s", name, count, entry != nullptr ? " (listed)" : count < REACHED_LEAST ? " (UNLISTED)" : "");
        }
        short_of += count < REACHED_LEAST && entry == nullptr ? 1 : 0;
    }
    fclose(file);
    printf("\n");
    for (uint32_t at = 0; at < listed_count; at++)
    {
        printf("pyco-script-coverage-codes: listed: %s: %s%s\n", listed[at].name, listed[at].reason, listed[at].seen ? "" : " (not in the programs file)");
    }
    if (names != _names_whole())
    {
        printf("pyco-script-coverage-codes: FAILED: %s holds %u names of the %u rows, built-ins and parsers' types; a whole file holds each\n", programs_path, names, _names_whole());
        whole = false;
    }
    if (short_of > 0)
    {
        printf("pyco-script-coverage-codes: FAILED: %u name(s) dispatched by fewer than %llu of the generator's programs and not listed (R4)\n", short_of, static_cast<unsigned long long>(REACHED_LEAST));
    }
    printf("pyco-script-coverage-codes: the generator's %llu programs over %u names: %u listed, %u short of %llu unlisted\n", programs, names, listed_count, short_of, static_cast<unsigned long long>(REACHED_LEAST));
    return whole && short_of == 0 && names > 0;
}

// Writes `text` to `path`; false when it can't.
static bool _plant(const char *path, const char *text)
{
    FILE *file = fopen(path, "w");
    bool written = file != nullptr && fputs(text, file) >= 0;
    return file != nullptr && fclose(file) == 0 && written;
}

// Writes a programs file of `programs` programs naming every row, built-in and parser's type but `dropped` (none when
// null), `add_int8` at 2 and `add_int16` at 9 and every other name at 400, through `_plant`; false when it can't.
static bool _plant_programs(const char *path, uint32_t programs, const char *dropped)
{
    static char text[65536];
    size_t used = static_cast<size_t>(snprintf(text, sizeof(text), "programs %u\n", programs));
    char name[128];
    for (uint32_t index = 0; index < bytecode::opcode_count() + bytecode::BUILT_IN_COUNT + 2 * bytecode::TYPE_COUNT; index++)
    {
        name[0] = 0;
        if (index < bytecode::opcode_count())
        {
            core::string_view_t row = bytecode::opcode_info(static_cast<bytecode::opcode_t>(index)).name;
            snprintf(name, sizeof(name), "%.*s", static_cast<int>(row.length), row.data);
        }
        else if (index < bytecode::opcode_count() + bytecode::BUILT_IN_COUNT)
        {
            core::string_view_t built_in = bytecode::built_in_name(static_cast<bytecode::built_in_t>(index - bytecode::opcode_count()));
            snprintf(name, sizeof(name), "string_call.%.*s", static_cast<int>(built_in.length), built_in.data);
        }
        else
        {
            uint32_t at = index - bytecode::opcode_count() - bytecode::BUILT_IN_COUNT;
            bytecode::type_t type = static_cast<bytecode::type_t>(at % bytecode::TYPE_COUNT);
            bool integer = at < bytecode::TYPE_COUNT;
            if (integer ? bytecode::is_integer(type) : bytecode::is_float(type))
            {
                core::string_view_t known = bytecode::type_name(type);
                snprintf(name, sizeof(name), "string_call.parse_%s.%.*s", integer ? "int" : "float", static_cast<int>(known.length), known.data);
            }
        }
        if (name[0] != 0 && (dropped == nullptr || strcmp(name, dropped) != 0) && used < sizeof(text))
        {
            unsigned count = strcmp(name, "add_int8") == 0 ? 2 : strcmp(name, "add_int16") == 0 ? 9 : 400;
            used += static_cast<size_t>(snprintf(text + used, sizeof(text) - used, "%s %u\n", name, count));
        }
    }
    return used < sizeof(text) && _plant(path, text);
}

static bool _compile_time_reach(const uint64_t *compiled, const char *compile_time_path);

// `--self-test` (R4): a whole programs file of 3,000 programs, `add_int8` at 2 and `add_int16` at 9, against a list
// that holds neither (fails), one that holds add_int8 (passes, add_int16 thin but over the floor), and a run of 100
// programs (fails); a list naming no row (fails); and the whole file with one name left out (fails, AQ351). R25's: a
// counts file's `compile_time.` line read into the compile-time VM's counts, and those counts, every name at 1 but
// `add_int8` at 0, against the empty list (fails), one that holds add_int8 (passes), one that holds add_int16 too,
// which was dispatched (fails), and the list naming no row (fails). Its files go to TMPDIR, removed after.
static int _self_test()
{
    const char *directory = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    char programs[1024];
    char few[1024];
    char empty[1024];
    char listed[1024];
    char wrong[1024];
    char short_file[1024];
    snprintf(short_file, sizeof(short_file), "%s/pyco-script-coverage-codes-short-%d.txt", directory, static_cast<int>(getpid()));
    snprintf(programs, sizeof(programs), "%s/pyco-script-coverage-codes-programs-%d.txt", directory, static_cast<int>(getpid()));
    snprintf(few, sizeof(few), "%s/pyco-script-coverage-codes-few-%d.txt", directory, static_cast<int>(getpid()));
    snprintf(empty, sizeof(empty), "%s/pyco-script-coverage-codes-empty-%d.txt", directory, static_cast<int>(getpid()));
    snprintf(listed, sizeof(listed), "%s/pyco-script-coverage-codes-listed-%d.txt", directory, static_cast<int>(getpid()));
    snprintf(wrong, sizeof(wrong), "%s/pyco-script-coverage-codes-wrong-%d.txt", directory, static_cast<int>(getpid()));
    bool planted = _plant_programs(programs, 3000, nullptr) && _plant_programs(few, 100, nullptr) && _plant(empty, "# nothing listed\n") && _plant(listed, "add_int8 a reason\n") &&
                   _plant(wrong, "no_such_row a reason\n") && _plant_programs(short_file, 3000, "string_call.parse_float.float64");
    int failed = planted ? 0 : 1;
    if (planted && _generator_reach(programs, empty))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a name at 2 of 3000 programs, unlisted, must fail\n");
        failed = 1;
    }
    if (planted && !_generator_reach(programs, listed))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a name at 2 of 3000 programs, listed, must pass\n");
        failed = 1;
    }
    if (planted && _generator_reach(few, empty))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a run of 100 programs must fail\n");
        failed = 1;
    }
    if (planted && _generator_reach(programs, wrong))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a list naming no row must fail\n");
        failed = 1;
    }
    if (planted && _generator_reach(short_file, listed))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a programs file cut short of its last name must fail (AQ351)\n");
        failed = 1;
    }
    // R25: the compile-time VM's counts, read from a counts file and held against its list.
    char counted[1024];
    char both[1024];
    snprintf(counted, sizeof(counted), "%s/pyco-script-coverage-codes-counted-%d.txt", directory, static_cast<int>(getpid()));
    snprintf(both, sizeof(both), "%s/pyco-script-coverage-codes-both-%d.txt", directory, static_cast<int>(getpid()));
    static uint64_t counts[_ROWS_MOST] = {};
    static uint64_t built_ins[bytecode::BUILT_IN_COUNT] = {};
    static uint64_t parses[2 * bytecode::TYPE_COUNT] = {};
    static uint64_t compiled[_PLACES] = {};
    bool read = planted && _plant(counted, "add_int16 5\ncompile_time.add_int16 3\n") && _plant(both, "add_int8 a reason\nadd_int16 another\n") &&
                _add_file(counted, counts, built_ins, parses, compiled);
    uint32_t add_int8 = 0;
    uint32_t add_int16 = 0;
    read = read && _row_named("add_int8", &add_int8) && _row_named("add_int16", &add_int16) && compiled[add_int16] == 3 && counts[add_int16] == 5 && compiled[add_int8] == 0;
    if (!read)
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a `compile_time.` line must count for the compile-time VM alone\n");
        failed = 1;
    }
    for (uint32_t place = 0; place < _PLACES; place++)
    {
        compiled[place] = place == add_int8 ? 0 : 1;
    }
    if (read && _compile_time_reach(compiled, empty))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a name the compile-time VM never dispatched, unlisted, must fail\n");
        failed = 1;
    }
    if (read && !_compile_time_reach(compiled, listed))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a name the compile-time VM never dispatched, listed, must pass\n");
        failed = 1;
    }
    if (read && _compile_time_reach(compiled, both))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a listed name the compile-time VM dispatched must fail\n");
        failed = 1;
    }
    if (read && _compile_time_reach(compiled, wrong))
    {
        printf("pyco-script-coverage-codes self-test: FAILED: a compile-time list naming no row must fail\n");
        failed = 1;
    }
    const char *const made[8] = {programs, few, empty, listed, wrong, short_file, counted, both};
    for (uint32_t at = 0; at < 8; at++)
    {
        remove(made[at]);
    }
    printf("pyco-script-coverage-codes self-test: %s\n", failed == 0 ? "passed" : "FAILED");
    return failed;
}

// R25's check of the compile-time VM (plans/006-abstraction 04, the reading cut's ruling): every row, built-in and
// parser's type the compile-time VM dispatched in the run, or listed in `path` with the reason it cannot be (a line
// `<name> <reason>`, `#` a comment); a name listed that it dispatched, or that names nothing, fails too, so the list
// stays exact. False when the run fails it, each failure printed.
static bool _compile_time_reach(const uint64_t *compiled, const char *compile_time_path)
{
    const char *path = compile_time_path;
    static _listed_t listed[_LISTED_MOST];
    uint32_t listed_count = 0;
    bool whole = true;
    FILE *file = fopen(compile_time_path, "r");
    if (!file)
    {
        printf("pyco-script-coverage-codes: FAILED: %s cannot be read\n", path);
        return false;
    }
    char line[512];
    while (fgets(line, sizeof(line), file))
    {
        char name[128];
        int consumed = 0;
        if (line[0] == '#' || sscanf(line, "%127s %n", name, &consumed) != 1)
        {
            continue;
        }
        if (listed_count == _LISTED_MOST || !_known(name))
        {
            printf("pyco-script-coverage-codes: FAILED: %s lists %s, %s\n", path, name, listed_count == _LISTED_MOST ? "past the most it may" : "which names nothing");
            whole = false;
            continue;
        }
        _listed_t &entry = listed[listed_count++];
        snprintf(entry.name, sizeof(entry.name), "%s", name);
        snprintf(entry.reason, sizeof(entry.reason), "%s", line + consumed);
        entry.reason[strcspn(entry.reason, "\n")] = 0;
        entry.seen = compiled[_name_place(name)] > 0;
    }
    fclose(file);
    uint32_t names = 0;
    uint32_t dispatched = 0;
    uint32_t unlisted = 0;
    char name[128];
    for (uint32_t place = 0; place < _PLACES; place++)
    {
        // The place's name, as a counts file writes it; places no name has are skipped.
        if (place < _ROWS_MOST)
        {
            if (place >= bytecode::opcode_count())
            {
                continue;
            }
            core::string_view_t known = bytecode::opcode_info(static_cast<bytecode::opcode_t>(place)).name;
            snprintf(name, sizeof(name), "%.*s", static_cast<int>(known.length), known.data);
        }
        else if (place < _ROWS_MOST + bytecode::BUILT_IN_COUNT)
        {
            core::string_view_t known = bytecode::built_in_name(static_cast<bytecode::built_in_t>(place - _ROWS_MOST));
            snprintf(name, sizeof(name), "string_call.%.*s", static_cast<int>(known.length), known.data);
        }
        else
        {
            uint32_t at = place - _ROWS_MOST - bytecode::BUILT_IN_COUNT;
            bool floats = at >= bytecode::TYPE_COUNT;
            bytecode::type_t type = static_cast<bytecode::type_t>(at % bytecode::TYPE_COUNT);
            if (!(floats ? bytecode::is_float(type) : bytecode::is_integer(type)))
            {
                continue;
            }
            core::string_view_t known = bytecode::type_name(type);
            snprintf(name, sizeof(name), "string_call.%s.%.*s", floats ? "parse_float" : "parse_int", static_cast<int>(known.length), known.data);
        }
        names++;
        bool listed_here = false;
        for (uint32_t index = 0; index < listed_count; index++)
        {
            listed_here = listed_here || strcmp(listed[index].name, name) == 0;
        }
        if (compiled[place] > 0)
        {
            dispatched++;
        }
        else if (!listed_here)
        {
            printf("pyco-script-coverage-codes: FAILED: the compile-time VM never dispatched %s, which %s does not list\n", name, path);
            unlisted++;
        }
    }
    for (uint32_t index = 0; index < listed_count; index++)
    {
        if (listed[index].seen)
        {
            printf("pyco-script-coverage-codes: FAILED: %s lists %s, which the compile-time VM dispatched\n", path, listed[index].name);
            whole = false;
        }
        else
        {
            printf("pyco-script-coverage-codes: the compile-time VM cannot dispatch %s: %s\n", listed[index].name, listed[index].reason);
        }
    }
    printf("pyco-script-coverage-codes: the compile-time VM dispatched %u of %u names, %u listed as out of its reach\n", dispatched, names, listed_count);
    return whole && unlisted == 0;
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
    if (first >= argument_count || rows > _ROWS_MOST || (programs_path == nullptr) != (unreached_path == nullptr))
    {
        fprintf(stderr, "usage: pyco-script-coverage-codes [--programs=<file> --unreached=<file>] [--compile-time-unreached=<file>] <counts file>...\n");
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
    // R4: the generator's own reach, when its programs file is given.
    bool reached = programs_path == nullptr || _generator_reach(programs_path, unreached_path);
    // R25: the compile-time VM's own, when its list is given.
    bool compile_time = compile_time_path == nullptr || _compile_time_reach(compiled, compile_time_path);
    return !whole ? 3 : !reached ? 4 : !compile_time ? 5 : 0;
}
