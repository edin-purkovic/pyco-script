// tools/reference_check.cpp - pyco-script-reference-check: the reference (tests/reference) held to a file of results
// written apart from it (plans/005-data 09 R19), the auditor's format: a line a result, tab-separated, the function's
// name, its arguments' bits in hex (two, space-separated, for `atan2` and `pow`), then the result's bits rounded to
// nearest, toward zero and away from zero. The width of the bits gives the format (8 digits `float32`, 16 `float64`).
// Each line's three results are evaluated and compared, a NaN alike with any NaN and nothing else alike; each line
// that differs or is not decided is printed, and the last line gives the counts. It exits 0 only when every line was
// read and every result agrees.
// Usage: pyco-script-reference-check <file>...

#include "reference/reference.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    bool _nan(reference::format_t format, uint64_t bits)
    {
        return format == reference::format_t::float32 ? (bits & 0x7FFFFFFFu) > 0x7F800000u : (bits & 0x7FFFFFFFFFFFFFFFu) > 0x7FF0000000000000u;
    }

    // Reads a hex field of `digits` digits at `*at`, past one separator; false when it is not one.
    bool _field(const char **at, uint32_t *digits, uint64_t *value)
    {
        const char *start = *at;
        char *end = nullptr;
        *value = strtoull(start, &end, 16);
        if (end == start || end - start > 16)
        {
            return false;
        }
        *digits = static_cast<uint32_t>(end - start);
        *at = end;
        while (**at == ' ' || **at == '\t')
        {
            (*at)++;
        }
        return true;
    }

    struct counts_t
    {
        uint64_t lines;
        uint64_t results;
        uint64_t differing;
        uint64_t undecided;
        uint64_t unreadable;
        uint32_t highest_fraction;
    };

    void _check_line(reference::context_t *context, const char *line, uint64_t number, const char *path, counts_t *counts)
    {
        char name[16] = {};
        uint32_t length = 0;
        while (line[length] != '\t' && line[length] != '\0' && length < sizeof(name) - 1)
        {
            name[length] = line[length];
            length++;
        }
        reference::function_t function = reference::function_t::sqrt;
        const char *at = line + length;
        while (*at == '\t')
        {
            at++;
        }
        if (!reference::function_named(name, &function))
        {
            printf("%s:%llu: no function `%s`\n", path, static_cast<unsigned long long>(number), name);
            counts->unreadable++;
            return;
        }
        bool two = function == reference::function_t::atan2 || function == reference::function_t::pow;
        uint64_t x = 0;
        uint64_t y = 0;
        uint64_t expected[3] = {};
        uint32_t digits = 0;
        uint32_t other = 0;
        bool read = _field(&at, &digits, &x) && (!two || _field(&at, &other, &y));
        for (uint32_t index = 0; index < 3 && read; index++)
        {
            read = _field(&at, &other, &expected[index]);
        }
        if (!read || (digits != 8 && digits != 16))
        {
            printf("%s:%llu: not a line of the format: %s\n", path, static_cast<unsigned long long>(number), line);
            counts->unreadable++;
            return;
        }
        reference::format_t format = digits == 8 ? reference::format_t::float32 : reference::format_t::float64;
        static const reference::mode_t MODES[3] = {reference::mode_t::nearest, reference::mode_t::toward_zero, reference::mode_t::away_from_zero};
        static const char *const MODE_NAMES[3] = {"nearest", "toward zero", "away from zero"};
        counts->lines++;
        for (uint32_t index = 0; index < 3; index++)
        {
            reference::outcome_t outcome = reference::evaluate(context, function, format, MODES[index], x, y);
            counts->results++;
            counts->highest_fraction = outcome.fraction_bits > counts->highest_fraction ? outcome.fraction_bits : counts->highest_fraction;
            bool alike = outcome.bits == expected[index] || (_nan(format, outcome.bits) && _nan(format, expected[index]));
            if (!outcome.decided)
            {
                counts->undecided++;
                printf("%s:%llu: %s %s: undecided at %u fraction bits\n", path, static_cast<unsigned long long>(number), name, MODE_NAMES[index],
                       outcome.fraction_bits);
            }
            else if (!alike)
            {
                counts->differing++;
                printf("%s:%llu: %s(%0*llx%s%.*llx) %s: %0*llx, the file's %0*llx\n", path, static_cast<unsigned long long>(number), name, digits,
                       static_cast<unsigned long long>(x), two ? ", " : "", two ? static_cast<int>(digits) : 0, static_cast<unsigned long long>(y),
                       MODE_NAMES[index], digits, static_cast<unsigned long long>(outcome.bits), digits, static_cast<unsigned long long>(expected[index]));
            }
        }
    }
} // namespace

int main(int argument_count, char **arguments)
{
    if (argument_count < 2)
    {
        fprintf(stderr, "usage: pyco-script-reference-check <file>...\n");
        return 2;
    }
    reference::context_t *context = reference::make_context();
    counts_t counts = {};
    clock_t began = clock();
    for (int index = 1; index < argument_count; index++)
    {
        FILE *file = fopen(arguments[index], "r");
        if (file == nullptr)
        {
            printf("%s: cannot be read\n", arguments[index]);
            counts.unreadable++;
            continue;
        }
        char line[256];
        uint64_t number = 0;
        while (fgets(line, sizeof(line), file) != nullptr)
        {
            number++;
            size_t length = strlen(line);
            while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r'))
            {
                line[--length] = '\0';
            }
            if (length == 0 || line[0] == '#')
            {
                continue;
            }
            _check_line(context, line, number, arguments[index], &counts);
        }
        fclose(file);
    }
    reference::free_context(context);
    double seconds = static_cast<double>(clock() - began) / CLOCKS_PER_SEC;
    bool held = counts.differing == 0 && counts.undecided == 0 && counts.unreadable == 0 && counts.lines > 0;
    printf("pyco-script-reference-check: %llu lines, %llu results, %llu differing, %llu undecided, %llu unreadable; at most %u fraction "
           "bits; %.1f s: %s\n",
           static_cast<unsigned long long>(counts.lines), static_cast<unsigned long long>(counts.results), static_cast<unsigned long long>(counts.differing),
           static_cast<unsigned long long>(counts.undecided), static_cast<unsigned long long>(counts.unreadable), counts.highest_fraction, seconds,
           held ? "held" : "NOT HELD");
    return held ? 0 : 1;
}
