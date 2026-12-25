// tests/fuzzer/reduction.cpp - a failing input reduced in processes of its own, each candidate replayed under the
// debugger and kept only while it fails as the input did (fuzzer.h): the planted crash's (run_tests.cpp) and the
// targets' long runs' (tests/spec/coverage_runs.cpp) one reducer.

#include "fuzzer.h"

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace fuzzer
    {
        namespace
        {
            // The library's namespace as a frame's demangled name begins with it. Its length is the literal's own,
            // never a number written beside it, which a rename of the namespace would leave behind (AQ57).
            constexpr char _LIBRARY_PREFIX[] = "pyco_script::";

            // Whether `function`, a frame's demangled name, is the library's: `pyco_script::<module>::` for one of its
            // modules (PYCO_SCRIPT_LIBRARY_MODULES, CMake's PYCO_SCRIPT_MODULES).
            bool _in_library(const char *function)
            {
                if (strncmp(function, _LIBRARY_PREFIX, sizeof(_LIBRARY_PREFIX) - 1) != 0)
                {
                    return false;
                }
                const char *name = function + sizeof(_LIBRARY_PREFIX) - 1;
                const char *end = strstr(name, "::");
                size_t length = end ? static_cast<size_t>(end - name) : 0;
                for (const char *at = PYCO_SCRIPT_LIBRARY_MODULES; length > 0 && *at != '\0';)
                {
                    const char *next = strchr(at, ' ');
                    size_t module = next ? static_cast<size_t>(next - at) : strlen(at);
                    if (module == length && strncmp(at, name, length) == 0)
                    {
                        return true;
                    }
                    at = next ? next + 1 : at + module;
                }
                return false;
            }

            struct _reduction_t
            {
                const char *command;
                const char *candidate_path;
                uint32_t candidates;
                const char *original; // the input's own signature, which every kept candidate must give
            };

            // A candidate written as a corpus of one and replayed by the command in a process of its own: its
            // failure's signature into `signature`, empty when it passed. False when it could not be run.
            bool _replayed(_reduction_t *reduction, const uint8_t *data, size_t size, char *signature)
            {
                signature[0] = '\0';
                reduction->candidates++;
                const seed_t candidate = {.data = data, .size = size};
                if (!write_corpus(reduction->candidate_path, {&candidate, 1}))
                {
                    return false;
                }
                char command[4096];
                snprintf(command, sizeof(command), "%s'%s' < /dev/null 2>&1", reduction->command, reduction->candidate_path);
                FILE *output = popen(command, "r");
                if (!output)
                {
                    return false;
                }
                signature_reader_t reader = {};
                char line[4096];
                while (test::read_line(output, line, sizeof(line)))
                {
                    read_signature_line(&reader, line);
                }
                pclose(output);
                failure_signature(&reader, signature, SIGNATURE_CAPACITY);
                return true;
            }

            bool _still_fails(void *user_data, const uint8_t *data, size_t size)
            {
                _reduction_t *reduction = static_cast<_reduction_t *>(user_data);
                char signature[SIGNATURE_CAPACITY];
                return _replayed(reduction, data, size, signature) && strcmp(signature, reduction->original) == 0;
            }
        } // namespace

        void read_signature_line(signature_reader_t *reader, const char *line)
        {
            const char *stop = strstr(line, "stop reason = ");
            const char *reported = strstr(line, "fuzz failure: ");
            const char *function = strchr(line, '`');
            if (stop && reader->reason[0] == '\0')
            {
                // The reason's words alone: what follows in parentheses can be an address, which differs between
                // inputs.
                const char *reason = stop + 14;
                size_t length = strcspn(reason, "\r\n");
                const char *open = strstr(reason, " (");
                length = open && static_cast<size_t>(open - reason) < length ? static_cast<size_t>(open - reason) : length;
                snprintf(reader->reason, sizeof(reader->reason), "%.*s", static_cast<int>(length), reason);
            }
            else if (reported && reader->reported[0] == '\0')
            {
                const char *what = reported + 14;
                snprintf(reader->reported, sizeof(reader->reported), "%.*s", static_cast<int>(strcspn(what, "\r\n")), what);
            }
            else if (strstr(line, "pyco-script-fuzzer: ") && strstr(line, "passed its") && strstr(line, "bound"))
            {
                reader->hang = true;
            }
            else if (reader->reason[0] != '\0' && reader->frame[0] == '\0' && strstr(line, "frame #") && function && _in_library(function + 1))
            {
                snprintf(reader->frame, sizeof(reader->frame), "%.*s", static_cast<int>(strcspn(function + 1, "(")), function + 1);
            }
        }

        void failure_signature(const signature_reader_t *reader, char *signature, size_t capacity)
        {
            if (reader->reason[0] != '\0')
            {
                snprintf(signature, capacity, "a trap: %s, in %s", reader->reason, reader->frame[0] != '\0' ? reader->frame : "no frame of the library");
            }
            else if (reader->hang)
            {
                snprintf(signature, capacity, "a hang: the watchdog ended it");
            }
            else if (reader->reported[0] != '\0')
            {
                snprintf(signature, capacity, "reported: %s", reader->reported);
            }
            else
            {
                signature[0] = '\0';
            }
        }

        bool reduce_in_processes(const allocator_t *allocator, const uint8_t *data, size_t size, const char *command, const char *candidate_path, core::array_t<uint8_t> *reduced, reduction_result_t *result)
        {
            *result = {};
            _reduction_t reduction = {.command = command, .candidate_path = candidate_path, .candidates = 0, .original = result->original};
            result->fails = _replayed(&reduction, data, size, result->original) && result->original[0] != '\0';
            bool made = result->fails && reduce(allocator, data, size, _still_fails, &reduction, reduced);
            // The reduced input replayed once more, so its signature is shown beside the input's, which it must equal.
            made = made && _replayed(&reduction, reduced->data, reduced->count, result->reduced);
            result->candidates = reduction.candidates;
            return made && strcmp(result->original, result->reduced) == 0;
        }
    } // namespace fuzzer
} // namespace pyco_script
