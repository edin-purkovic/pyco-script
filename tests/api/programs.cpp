// tests/api/programs.cpp - what the API suite's cases share (cases.h): a host's files in memory and a text compiled.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

text_t text_of(const char *text)
{
    return {.data = text, .length = static_cast<uint32_t>(strlen(text))};
}

bool calls_main(host_t *host)
{
    const entry_row_t main = {.name = "main", .signature = "function()", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .any_results = true, .optional = false};
    return expect_entry(host, &main);
}

bool same_text(text_t text, const char *expected)
{
    size_t length = strlen(expected);
    return text.length == length && (length == 0 || memcmp(text.data, expected, length) == 0);
}

// Each file directly in `directory`: its path is the directory's, a `/`, and a name with no `/`.
static bool _list(void *user_data, text_t directory, void *list, bool (*found)(void *list, text_t path))
{
    const api_files_t *files = static_cast<const api_files_t *>(user_data);
    for (uint32_t index = 0; index < files->count; index++)
    {
        text_t path = text_of(files->files[index].path);
        uint32_t start = directory.length > 0 ? directory.length + 1 : 0;
        bool inside = directory.length == 0 || (path.length > start && memcmp(path.data, directory.data, directory.length) == 0 && path.data[directory.length] == '/');
        bool direct = inside && memchr(path.data + start, '/', path.length - start) == nullptr;
        if (direct && !found(list, path))
        {
            return false;
        }
    }
    return true;
}

static bool _read(void *user_data, text_t path, text_t *text)
{
    const api_files_t *files = static_cast<const api_files_t *>(user_data);
    for (uint32_t index = 0; index < files->count; index++)
    {
        text_t named = text_of(files->files[index].path);
        if (named.length == path.length && memcmp(named.data, path.data, path.length) == 0)
        {
            *text = text_of(files->files[index].text);
            return true;
        }
    }
    return false;
}

source_files_t source_files(const api_files_t *files)
{
    return {.user_data = const_cast<api_files_t *>(files), .list = _list, .read = _read};
}

program_t *compile_printed(compiler_t *compiler, const char *text, const compile_options_t &options, compiled_t *compiled)
{
    program_t *program = nullptr;
    compiled_t status = compile_text(compiler, text_of(text), options, &program);
    if (compiled)
    {
        *compiled = status;
    }
    if (status != compiled_t::compiled)
    {
        text_t shown = diagnostics_text(compiler);
        text_t faulted = fault(compiler);
        printf("not compiled (%u): %.*s%.*s\n", static_cast<uint32_t>(status), static_cast<int>(shown.length), shown.data, static_cast<int>(faulted.length), faulted.data);
    }
    return program;
}
