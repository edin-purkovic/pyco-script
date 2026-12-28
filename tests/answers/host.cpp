// tests/answers/host.cpp - runs the programs of the sets with worked-out answers (tests/answers/answers.py), over
// pyco_script.h alone, as any host would:
//
//     pyco-script-answers-host <a file that names a program a line> <the file the answers go to>
//
// Each program is compiled optimized and unoptimized, and its `main :: function() int` is called. Its answer is one
// line, the same at both levels:
//
//     7                        what `main` returned
//     trap division_by_zero    the trap that ended it
//     e0902 e0310              refused: the codes of its errors, each once, in the diagnostics' order
//
// Any other end says what it is (`fault`, `unsupported`, `refused`, `mismatched`), and two levels that end apart are
// both named. After a refused program's line comes what the compiler said, each line of it begun by two spaces.
// The last line is END, so a run that stopped early is seen as one.
//
// A program is one text. It may hold several modules: a line `# file: gfx/colour.pyco` begins each after the root,
// which is main.pyco.

#include <pyco-script/pyco_script.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // The largest program read; the sets' are a few tens of kilobytes.
    constexpr size_t _TEXT_MOST = size_t(1) << 20;
    constexpr uint32_t _MODULES_MOST = 16;
    constexpr uint32_t _ANSWER_MOST = 512;
    // A program that would loop without end traps instead.
    constexpr uint64_t _STEPS_MOST = 2'000'000;
    constexpr char _MODULE_LINE[] = "\n# file: ";
    constexpr uint32_t _MODULE_LINE_LENGTH = sizeof(_MODULE_LINE) - 1;

    struct module_text_t
    {
        text_t path;
        text_t text;
    };

    struct modules_t
    {
        module_text_t modules[_MODULES_MOST];
        uint32_t count;
    };

    struct answer_t
    {
        char text[_ANSWER_MOST];
        uint32_t length;
    };

    char _text[_TEXT_MOST + 1];

    bool _equal(text_t left, text_t right)
    {
        return left.length == right.length && (left.length == 0 || memcmp(left.data, right.data, left.length) == 0);
    }

    text_t _text_of(const char *text)
    {
        return {.data = text, .length = static_cast<uint32_t>(strlen(text))};
    }

    bool _list(void *user_data, text_t directory, void *list, bool (*found)(void *list, text_t path))
    {
        const modules_t *modules = static_cast<const modules_t *>(user_data);
        for (uint32_t index = 0; index < modules->count; index++)
        {
            text_t path = modules->modules[index].path;
            uint32_t folder = path.length;
            while (folder > 0 && path.data[folder - 1] != '/')
            {
                folder--;
            }
            text_t parent = {.data = path.data, .length = folder == 0 ? 0 : folder - 1};
            if (_equal(directory, parent) && !found(list, path))
            {
                return false;
            }
        }
        return true;
    }

    bool _read(void *user_data, text_t path, text_t *text)
    {
        const modules_t *modules = static_cast<const modules_t *>(user_data);
        for (uint32_t index = 0; index < modules->count; index++)
        {
            if (_equal(path, modules->modules[index].path))
            {
                *text = modules->modules[index].text;
                return true;
            }
        }
        return false;
    }

    // The program's text cut into its modules; false when it holds more than _MODULES_MOST or a line with no end.
    bool _cut(const char *text, modules_t *modules)
    {
        text_t path = _text_of("main.pyco");
        const char *at = text;
        while (modules->count < _MODULES_MOST)
        {
            const char *next = strstr(at, _MODULE_LINE);
            uint32_t length = static_cast<uint32_t>(next != nullptr ? next + 1 - at : static_cast<ptrdiff_t>(strlen(at)));
            modules->modules[modules->count] = {.path = path, .text = {.data = at, .length = length}};
            modules->count++;
            if (next == nullptr)
            {
                return true;
            }
            const char *name = next + _MODULE_LINE_LENGTH;
            const char *end = strchr(name, '\n');
            if (end == nullptr)
            {
                return false;
            }
            path = {.data = name, .length = static_cast<uint32_t>(end - name)};
            at = end + 1;
        }
        return false;
    }

    void _add(answer_t *answer, text_t text)
    {
        uint32_t room = _ANSWER_MOST - answer->length;
        uint32_t length = text.length < room ? text.length : room;
        if (length != 0)
        {
            memcpy(answer->text + answer->length, text.data, length);
            answer->length += length;
        }
    }

    // The codes of the errors, each once: `e0902 e0310`.
    void _add_errors(answer_t *answer, const compiler_t *compiler)
    {
        uint32_t count = diagnostic_count(compiler);
        for (uint32_t index = 0; index < count; index++)
        {
            diagnostic_t error = diagnostic(compiler, index);
            bool named = error.severity != severity_t::error;
            for (uint32_t before = 0; before < index && !named; before++)
            {
                diagnostic_t other = diagnostic(compiler, before);
                named = other.severity == severity_t::error && _equal(other.code, error.code);
            }
            if (!named)
            {
                _add(answer, _text_of(answer->length == 0 ? "e" : " e"));
                _add(answer, {.data = error.code.data + 1, .length = error.code.length - 1});
            }
        }
    }

    void _add_run(answer_t *answer, const program_t *program)
    {
        context_options_t options = {};
        options.step_budget = _STEPS_MOST;
        context_t *context = create_context(options);
        if (context == nullptr)
        {
            _add(answer, _text_of("refused"));
            return;
        }
        int32_t result = 0;
        switch (call(context, find_entry<int32_t()>(program, "main"), &result))
        {
            case call_status_t::returned:
            {
                char number[16];
                snprintf(number, sizeof(number), "%d", result);
                _add(answer, _text_of(number));
                break;
            }
            case call_status_t::trapped:
                _add(answer, _text_of("trap "));
                _add(answer, trap(context).name);
                break;
            case call_status_t::none:
            case call_status_t::mismatched:
            case call_status_t::broken_promise:
            case call_status_t::busy:
                _add(answer, _text_of("mismatched"));
                break;
        }
        destroy(context);
    }

    // The program compiled at one level and, compiled, run.
    compiled_t _answer(compiler_t *compiler, modules_t *modules, bool unoptimized, answer_t *answer)
    {
        compile_options_t options = {};
        options.root = modules->modules[0].path;
        options.files = {.user_data = modules, .list = _list, .read = _read};
        options.unoptimized = unoptimized;
        program_t *program = nullptr;
        const compiled_t status = compile(compiler, options, &program);
        switch (status)
        {
            case compiled_t::compiled:
                _add_run(answer, program);
                break;
            case compiled_t::failed:
                _add_errors(answer, compiler);
                break;
            case compiled_t::unsupported:
                _add(answer, _text_of("unsupported "));
                _add(answer, unsupported_feature(compiler));
                break;
            case compiled_t::faulted:
                _add(answer, _text_of("fault "));
                _add(answer, fault(compiler));
                break;
            case compiled_t::none:
            case compiled_t::refused:
            case compiled_t::bad_host:
                _add(answer, _text_of("refused"));
                break;
        }
        destroy(program);
        return status;
    }

    void _write(FILE *out, text_t text)
    {
        fwrite(text.data, 1, text.length, out);
    }

    // `text` with two spaces before each of its lines.
    void _write_said(FILE *out, text_t text)
    {
        bool begins = true;
        for (uint32_t index = 0; index < text.length; index++)
        {
            if (begins)
            {
                fputs("  ", out);
            }
            fputc(text.data[index], out);
            begins = text.data[index] == '\n';
        }
        if (!begins)
        {
            fputc('\n', out);
        }
    }

    // One program's answer, and what the compiler said of it, to `out`; false when it can't be read or cut.
    bool _run(const char *path, FILE *out)
    {
        FILE *file = fopen(path, "rb");
        if (file == nullptr)
        {
            return false;
        }
        size_t length = fread(_text, 1, _TEXT_MOST, file);
        bool whole = feof(file) != 0;
        fclose(file);
        _text[length] = 0;
        modules_t modules = {};
        if (!whole || !_cut(_text, &modules))
        {
            return false;
        }
        compiler_t *compiler = create_compiler();
        if (compiler == nullptr)
        {
            return false;
        }
        answer_t unoptimized = {};
        _answer(compiler, &modules, true, &unoptimized);
        answer_t optimized = {};
        const compiled_t status = _answer(compiler, &modules, false, &optimized);
        text_t first = {.data = optimized.text, .length = optimized.length};
        text_t second = {.data = unoptimized.text, .length = unoptimized.length};
        if (_equal(first, second))
        {
            _write(out, first);
        }
        else
        {
            fputs("optimized ", out);
            _write(out, first);
            fputs(", unoptimized ", out);
            _write(out, second);
        }
        fputc('\n', out);
        if (status == compiled_t::failed)
        {
            _write_said(out, diagnostics_text(compiler));
        }
        destroy(compiler);
        return true;
    }
} // namespace

int main(int argument_count, char **arguments)
{
    if (argument_count != 3)
    {
        printf("pyco-script-answers-host <a file that names a program a line> <the file the answers go to>\n");
        return 2;
    }
    FILE *list = fopen(arguments[1], "rb");
    FILE *out = fopen(arguments[2], "wb");
    if (list == nullptr || out == nullptr)
    {
        printf("pyco-script-answers-host: %s could not be opened\n", list == nullptr ? arguments[1] : arguments[2]);
        return 2;
    }
    char path[4096];
    while (fgets(path, sizeof(path), list) != nullptr)
    {
        path[strcspn(path, "\n")] = 0;
        if (!_run(path, out))
        {
            printf("pyco-script-answers-host: %s could not be read\n", path);
            return 2;
        }
        // Each program's lines are out before the next runs, so a run that stops leaves what came before it.
        fflush(out);
    }
    fputs("END\n", out);
    fclose(out);
    fclose(list);
    return 0;
}
