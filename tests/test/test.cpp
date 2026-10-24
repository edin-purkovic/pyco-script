// test/test.cpp - the test runner (test/test.h): checking a suite's case table, reading the command line, running the
// selected cases and reporting them. Every line it writes goes through the run's output, so tests/runner/ can run the
// runner on tables of its own and read back what it said.

#include "test.h"

#include <pyco/src/internal.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

namespace pyco
{
    namespace test
    {
        constexpr uint32_t _LINE_SIZE = 1024;

        static void _write_standard_output(const char *line)
        {
            fputs(line, stdout);
            fputc('\n', stdout);
            fflush(stdout); // a case that crashes after a failure must not take the failure's line with it
        }

        static void _write(const output_t &output, const char *line)
        {
            if (output.write)
            {
                output.write(output.user_data, line);
            }
            else
            {
                _write_standard_output(line);
            }
        }

        // The program's file name, without its directory: what begins each line of the report.
        static const char *_program_name(int32_t argument_count, const char *const *arguments)
        {
            if (argument_count < 1 || !arguments[0])
            {
                return "pyco-tests";
            }
            const char *name = arguments[0];
            for (const char *character = arguments[0]; *character; character++)
            {
                if (*character == '/' || *character == '\\')
                {
                    name = character + 1;
                }
            }
            return name;
        }

        // A case name is snake_case, as names in Pyco are: a lower-case letter or `_`, then lower-case letters, digits
        // and `_`.
        static bool _is_case_name(const char *name)
        {
            if (!name || !*name)
            {
                return false;
            }
            for (const char *character = name; *character; character++)
            {
                bool lower = *character >= 'a' && *character <= 'z';
                bool digit = *character >= '0' && *character <= '9';
                if (!lower && *character != '_' && (!digit || character == name))
                {
                    return false;
                }
            }
            return true;
        }

        // A filter is a case's exact name, or a prefix followed by `*`.
        static bool _matches(const char *filter, const char *name)
        {
            size_t length = strlen(filter);
            if (length > 0 && filter[length - 1] == '*')
            {
                return strncmp(filter, name, length - 1) == 0;
            }
            return strcmp(filter, name) == 0;
        }

        static bool _is_option(const char *argument)
        {
            return argument[0] == '-' && argument[1] == '-';
        }

        // `<prefix>N`, N in decimal from `minimum` to `maximum`. Returns false for anything else, the option's name
        // included, so a misspelt option is an unknown one.
        static bool _number_option(const char *argument, const char *prefix, uint64_t minimum, uint64_t maximum, uint64_t *number)
        {
            size_t prefix_length = strlen(prefix);
            if (strncmp(argument, prefix, prefix_length) != 0 || !argument[prefix_length])
            {
                return false;
            }
            uint64_t value = 0;
            for (const char *digit = argument + prefix_length; *digit; digit++)
            {
                if (*digit < '0' || *digit > '9' || value > (UINT64_MAX - 9) / 10)
                {
                    return false;
                }
                value = value * 10 + static_cast<uint64_t>(*digit - '0');
            }
            if (value < minimum || value > maximum)
            {
                return false;
            }
            *number = value;
            return true;
        }

        // One recorded misuse, as the text after "memory: ".
        static void _describe(char *text, size_t size, const core::tracking_error_t &error)
        {
            unsigned long long sequence = error.sequence;
            unsigned long long block_size = error.size;
            unsigned long long given = error.given;
            switch (error.kind)
            {
            case core::tracking_error_kind_t::none:
                snprintf(text, size, "no error");
                return;
            case core::tracking_error_kind_t::unknown_free:
                snprintf(text, size, "free of a pointer that is not allocated here (freed twice, or never allocated)");
                return;
            case core::tracking_error_kind_t::unknown_reallocate:
                snprintf(text, size, "reallocate of a pointer that is not allocated here (freed, or never allocated)");
                return;
            case core::tracking_error_kind_t::size_mismatch:
                snprintf(text, size, "allocation #%llu (%llu bytes) freed or reallocated with size %llu", sequence, block_size, given);
                return;
            case core::tracking_error_kind_t::alignment_mismatch:
                snprintf(text, size, "allocation #%llu (%llu bytes, alignment %llu) freed or reallocated with alignment %llu", sequence, block_size,
                         static_cast<unsigned long long>(error.alignment), given);
                return;
            case core::tracking_error_kind_t::guard_damaged:
                snprintf(text, size, "allocation #%llu (%llu bytes) written past its end", sequence, block_size);
                return;
            }
        }

        constexpr uint32_t _REPORTED_LEAKS = 8;

        // A case's memory, once it has returned: every recorded misuse, then every block still live, each a FAIL line.
        static void _report_memory(context_t *context, core::tracking_allocator_t *tracking)
        {
            char line[_LINE_SIZE];
            core::check(tracking);
            uint32_t error_count = core::error_count(tracking);
            for (uint32_t index = 0; index < error_count && index < core::TRACKING_KEPT_ERRORS; index++)
            {
                char description[_LINE_SIZE / 2];
                _describe(description, sizeof(description), core::error(tracking, index));
                snprintf(line, sizeof(line), "FAIL %s memory: %s", context->_case_name, description);
                _write(context->_output, line);
            }
            if (error_count > core::TRACKING_KEPT_ERRORS)
            {
                snprintf(line, sizeof(line), "FAIL %s memory: and %u more errors", context->_case_name, error_count - core::TRACKING_KEPT_ERRORS);
                _write(context->_output, line);
            }
            core::tracking_leak_t leaks[_REPORTED_LEAKS];
            uint32_t leak_count = core::leaks(tracking, leaks, _REPORTED_LEAKS);
            for (uint32_t index = 0; index < leak_count && index < _REPORTED_LEAKS; index++)
            {
                snprintf(line, sizeof(line), "FAIL %s leak: allocation #%llu, %llu bytes", context->_case_name, static_cast<unsigned long long>(leaks[index].sequence),
                         static_cast<unsigned long long>(leaks[index].size));
                _write(context->_output, line);
            }
            if (leak_count > _REPORTED_LEAKS)
            {
                snprintf(line, sizeof(line), "FAIL %s leak: and %u more", context->_case_name, leak_count - _REPORTED_LEAKS);
                _write(context->_output, line);
            }
            context->_failure_count += error_count + leak_count;
        }

        // Whether the command line selects a case: every case when it names none, otherwise the cases a filter matches.
        static bool _selected(const char *name, int32_t argument_count, const char *const *arguments)
        {
            bool any_filter = false;
            for (int32_t argument = 1; argument < argument_count; argument++)
            {
                if (_is_option(arguments[argument]))
                {
                    continue;
                }
                any_filter = true;
                if (_matches(arguments[argument], name))
                {
                    return true;
                }
            }
            return !any_filter;
        }

        // A table the runner refuses, and why, so the suite fails with a usage error rather than run half a table.
        static bool _check_table(const case_t *cases, uint32_t case_count, const output_t &output, const char *program)
        {
            char line[_LINE_SIZE];
            for (uint32_t case_index = 0; case_index < case_count; case_index++)
            {
                const case_t &entry = cases[case_index];
                if (!_is_case_name(entry.name) || !entry.run)
                {
                    snprintf(line, sizeof(line), "%s: case %u in the table needs a snake_case name and a function (it has \"%s\")", program, case_index, entry.name ? entry.name : "");
                    _write(output, line);
                    return false;
                }
                for (uint32_t earlier = 0; earlier < case_index; earlier++)
                {
                    if (strcmp(cases[earlier].name, entry.name) == 0)
                    {
                        snprintf(line, sizeof(line), "%s: the case name \"%s\" is in the table twice", program, entry.name);
                        _write(output, line);
                        return false;
                    }
                }
            }
            return true;
        }

        int32_t run(const case_t *cases, uint32_t case_count, int32_t argument_count, const char *const *arguments, const run_description_t &description)
        {
            const output_t &output = description.output;
            const char *program = _program_name(argument_count, arguments);
            char line[_LINE_SIZE];

            if (!_check_table(cases, case_count, output, program))
            {
                return 2;
            }

            bool list = false;
            uint64_t break_at = 0;
            uint64_t seed = 0;
            bool seeded = false;
            uint64_t iterations = 0;
            for (int32_t argument = 1; argument < argument_count; argument++)
            {
                const char *text = arguments[argument];
                if (_is_option(text))
                {
                    if (strcmp(text, "--list") == 0)
                    {
                        list = true;
                        continue;
                    }
                    if (_number_option(text, "--break-at=", 1, UINT64_MAX, &break_at) || _number_option(text, "--iterations=", 1, UINT32_MAX, &iterations))
                    {
                        continue;
                    }
                    if (_number_option(text, "--seed=", 0, UINT64_MAX, &seed))
                    {
                        seeded = true;
                        continue;
                    }
                    snprintf(line, sizeof(line), "%s: unknown option %s (the options are --list, --break-at=N, --seed=N, --iterations=N, case names, and prefixes ending in *)", program, text);
                    _write(output, line);
                    return 2;
                }
                bool matched = false;
                for (uint32_t case_index = 0; case_index < case_count && !matched; case_index++)
                {
                    matched = _matches(text, cases[case_index].name);
                }
                if (!matched)
                {
                    snprintf(line, sizeof(line), "%s: no case matches \"%s\"", program, text);
                    _write(output, line);
                    return 2;
                }
            }

            if (list)
            {
                for (uint32_t case_index = 0; case_index < case_count; case_index++)
                {
                    if (_selected(cases[case_index].name, argument_count, arguments))
                    {
                        _write(output, cases[case_index].name);
                    }
                }
                return 0;
            }

            if (!seeded)
            {
                seed = core::mix64(static_cast<uint64_t>(time(nullptr)));
            }
            uint32_t cases_run = 0;
            uint32_t checks = 0;
            uint32_t cases_failed = 0;
            for (uint32_t case_index = 0; case_index < case_count; case_index++)
            {
                const case_t &entry = cases[case_index];
                if (!_selected(entry.name, argument_count, arguments))
                {
                    continue;
                }
                core::tracking_allocator_t tracking = {.break_at = break_at};
                const allocator_t *tracked = core::allocator_of(&tracking);
                context_t context = {.allocator = tracked, ._case_name = entry.name, ._output = output, ._seed = seed, ._iterations = static_cast<uint32_t>(iterations)};
                entry.run(&context);
                _report_memory(&context, &tracking);
                core::destroy(&tracking);
                cases_run++;
                checks += context._check_count;
                if (context._failure_count > 0)
                {
                    cases_failed++;
                    if (context._seed_used)
                    {
                        unsigned long long shown = seed;
                        snprintf(line, sizeof(line), "%s: case %s used seed %llu; --seed=%llu repeats it", program, entry.name, shown, shown);
                        _write(output, line);
                    }
                }
            }

            snprintf(line, sizeof(line), "%s: %u cases, %u checks, %u failed", program, cases_run, checks, cases_failed);
            _write(output, line);
            return cases_failed > 0 ? 1 : 0;
        }

        uint64_t seed(context_t *context)
        {
            context->_seed_used = true;
            return context->_seed;
        }

        uint32_t iterations(const context_t *context, uint32_t default_count)
        {
            return context->_iterations ? context->_iterations : default_count;
        }

        void fail_at(context_t *context, const char *file, int32_t line, const char *message)
        {
            _check(context, false, file, line, message);
        }

        uint64_t next(random_t *random)
        {
            random->state += 0x9E3779B97F4A7C15ull;
            uint64_t value = random->state;
            value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
            value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
            return value ^ (value >> 31);
        }

        uint32_t below(random_t *random, uint32_t bound)
        {
            return static_cast<uint32_t>(((next(random) >> 32) * bound) >> 32);
        }

        bool _check(context_t *context, bool passed, const char *file, int32_t line, const char *expression)
        {
            context->_check_count++;
            if (passed)
            {
                return true;
            }
            context->_failure_count++;
            char text[_LINE_SIZE];
            snprintf(text, sizeof(text), "FAIL %s %s:%d: %s", context->_case_name, file, static_cast<int>(line), expression);
            _write(context->_output, text);
            return false;
        }

        void _report_unequal(context_t *context, const char *file, int32_t line, const char *actual_text, const char *expected_text, const char *actual_value, const char *expected_value)
        {
            context->_check_count++;
            context->_failure_count++;
            char text[_LINE_SIZE];
            snprintf(text, sizeof(text), "FAIL %s %s:%d: %s == %s: %s is not %s", context->_case_name, file, static_cast<int>(line), actual_text, expected_text, actual_value, expected_value);
            _write(context->_output, text);
        }

        bool _equal(const char *actual, const char *expected)
        {
            if (!actual || !expected)
            {
                return actual == expected;
            }
            return strcmp(actual, expected) == 0;
        }

        bool _equal(char *actual, char *expected)
        {
            return _equal(static_cast<const char *>(actual), static_cast<const char *>(expected));
        }

        void _format(char *text, uint32_t size, bool value)
        {
            snprintf(text, size, "%s", value ? "true" : "false");
        }

        // Nine and seventeen significant digits are enough for any float32 and float64 to read back exactly.
        void _format(char *text, uint32_t size, float32_t value)
        {
            snprintf(text, size, "%.9g", static_cast<float64_t>(value));
        }

        void _format(char *text, uint32_t size, float64_t value)
        {
            snprintf(text, size, "%.17g", value);
        }

        // A string as the specification writes one in an expectation (docs/language/README.md): in double quotes, with
        // \\ \" \n \t \r escaped and any other control character as \xNN, so a report stays one line whatever the
        // string holds. A string too long for `text` is cut, and still closes its quote.
        void _format(char *text, uint32_t size, const char *value)
        {
            if (!value)
            {
                snprintf(text, size, "null");
                return;
            }
            if (size < 3)
            {
                text[0] = 0;
                return;
            }
            uint32_t length = 0;
            text[length++] = '"';
            // The longest piece written at once is a four-character \xNN, and the closing quote and terminator follow.
            for (const char *character = value; *character && length + 6 < size; character++)
            {
                unsigned char byte = static_cast<unsigned char>(*character);
                char escaped = 0;
                if (byte == '\\' || byte == '"')
                {
                    escaped = static_cast<char>(byte);
                }
                else if (byte == '\n')
                {
                    escaped = 'n';
                }
                else if (byte == '\t')
                {
                    escaped = 't';
                }
                else if (byte == '\r')
                {
                    escaped = 'r';
                }
                if (escaped)
                {
                    text[length++] = '\\';
                    text[length++] = escaped;
                }
                else if (byte < 0x20 || byte == 0x7F)
                {
                    snprintf(text + length, size - length, "\\x%02X", byte);
                    length += 4;
                }
                else
                {
                    text[length++] = *character;
                }
            }
            text[length++] = '"';
            text[length] = 0;
        }

        void _format(char *text, uint32_t size, char *value)
        {
            _format(text, size, static_cast<const char *>(value));
        }

        void _format_signed(char *text, uint32_t size, int64_t value)
        {
            snprintf(text, size, "%lld", static_cast<long long>(value)); // %lld is long long on every platform; int64_t is not
        }

        void _format_unsigned(char *text, uint32_t size, uint64_t value)
        {
            snprintf(text, size, "%llu", static_cast<unsigned long long>(value));
        }
    } // namespace test
} // namespace pyco
