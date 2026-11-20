// tests/coverage/codes.cpp - pyco-script-coverage-codes, the coverage preset's tool (plans/003 10 R5): the VM's count
// of each row's dispatches, as each process of the coverage run wrote it at exit (test.cpp, PYCO_SCRIPT_CODE_COUNTS),
// summed over the files named on its command line, and every row of the opcode table no process dispatched, named;
// `string_call`'s built-ins likewise, and each parser by each type of its kind (005-data 10 R5, R10). It fails on a
// file it cannot read or a row the table does not have, and (AQ330, 005-10-2) on any row, built-in or parser's type
// that no process dispatched, after naming them: the coverage run's suites name a case for each row the fuzzes may
// miss, so a row undispatched is a case lost or a row no program reaches, never a draw of the generator's.
//
//   pyco-script-coverage-codes <counts file>...

#include <pyco-script/src/bytecode/bytecode.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

constexpr uint32_t _ROWS_MOST = 512; // two pages of 256 codes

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

// Adds one file's counts into `counts`, `built_ins` and `parses`; false, with why, when it cannot be read or names a
// row, a built-in or a parser's type the table lacks.
static bool _add_file(const char *path, uint64_t *counts, uint64_t *built_ins, uint64_t *parses)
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

int main(int argument_count, char **arguments)
{
    uint32_t rows = bytecode::opcode_count();
    if (argument_count < 2 || rows > _ROWS_MOST)
    {
        fprintf(stderr, "usage: pyco-script-coverage-codes <counts file>...\n");
        return 2;
    }
    uint64_t counts[_ROWS_MOST] = {};
    uint64_t built_ins[bytecode::BUILT_IN_COUNT] = {};
    uint64_t parses[2 * bytecode::TYPE_COUNT] = {};
    for (int32_t index = 1; index < argument_count; index++)
    {
        if (!_add_file(arguments[index], counts, built_ins, parses))
        {
            return 1;
        }
    }
    uint32_t dispatched = 0;
    for (uint32_t row = 0; row < rows; row++)
    {
        dispatched += counts[row] > 0 ? 1 : 0;
    }
    printf("pyco-script-coverage-codes: the VM dispatched %u of the table's %u rows, over %d processes\n", dispatched, rows, argument_count - 1);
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
    return whole ? 0 : 3;
}
