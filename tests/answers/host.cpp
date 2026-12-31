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
// A program may tell where each step of its run stands, in two comments: `# steps: 9 10 4 4`, the line of each, the
// entry's first, and, where a trap ends it, `# trap: 6`. It is then held to them: its count, its trap's line, and, run
// again under each smaller budget, where that budget ends it and what it had spent. It may tell the call stack too, in
// `# frames: main leaf<inner:10<main:14`, for each step the functions that it stands in, each past the innermost with
// the line that it was called at, and the same after the trap's line; and in `# levels: 1 2 0` the depth that each step
// asks for, 0 where it is a loop's. It is then held to the frames of each report, and run again at every smaller depth.
// What doesn't hold is said after its answer.
//
// A program may import the host's own module, `outside`, whose `joined(a, b)` gives (a * 2 + b * 3 + 5) % 1009.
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

    // The host that every program is compiled with: `outside`.
    int32_t _joined(host_call_t *call, int32_t a, int32_t b)
    {
        (void)call;
        return (a * 2 + b * 3 + 5) % 1009;
    }

    host_t *_host = nullptr;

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

    // Where a program's steps stand, as it tells it, and its trap; `count` 0 for one that doesn't.
    constexpr uint32_t _STEPS_TOLD_MOST = 512;
    struct steps_t
    {
        uint32_t lines[_STEPS_TOLD_MOST];
        uint32_t count;
        uint32_t trap_line;
        const char *frames[_STEPS_TOLD_MOST]; // each one's, up to a space or its line's end; null where none are told
        const char *trap_frames;
        uint32_t levels[_STEPS_TOLD_MOST];
        uint32_t deepest; // 0 where none are told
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

    void _add_number(answer_t *answer, const char *before, uint64_t number)
    {
        char text[64];
        snprintf(text, sizeof(text), "%s%llu", before, static_cast<unsigned long long>(number));
        _add(answer, _text_of(text));
    }

    steps_t _steps_told(const char *text)
    {
        steps_t told = {};
        const char *at = strstr(text, "\n# steps: ");
        for (at = at != nullptr ? at + 9 : nullptr; at != nullptr && *at == ' ' && told.count < _STEPS_TOLD_MOST;)
        {
            char *end = nullptr;
            told.lines[told.count++] = static_cast<uint32_t>(strtoul(at + 1, &end, 10));
            at = end;
        }
        const char *trapped = strstr(text, "\n# trap: ");
        char *after = nullptr;
        told.trap_line = trapped != nullptr ? static_cast<uint32_t>(strtoul(trapped + 9, &after, 10)) : 0;
        told.trap_frames = trapped != nullptr && *after == ' ' ? after + 1 : nullptr;
        at = strstr(text, "\n# frames: ");
        at = at != nullptr ? at + 10 : nullptr;
        for (uint32_t step = 0; at != nullptr && *at == ' ' && step < told.count; step++)
        {
            told.frames[step] = at + 1;
            at += 1 + strcspn(at + 1, " \n");
        }
        at = strstr(text, "\n# levels: ");
        at = at != nullptr ? at + 10 : nullptr;
        for (uint32_t step = 0; at != nullptr && *at == ' ' && step < told.count; step++)
        {
            char *end = nullptr;
            told.levels[step] = static_cast<uint32_t>(strtoul(at + 1, &end, 10));
            told.deepest = told.levels[step] > told.deepest ? told.levels[step] : told.deepest;
            at = end;
        }
        return told;
    }

    // Holds the last trap's frames to `leaf<inner:10<main:14`: each one's function, and, past the innermost, whose line
    // is the trap's, the line that it called at, after the frame's last colon, since a function written as an argument
    // has one in its name. Where they differ it says which frame.
    bool _add_frames(answer_t *answer, const context_t *context, const char *told)
    {
        const uint32_t count = trap_frame_count(context);
        for (uint32_t frame = 0; told != nullptr; frame++)
        {
            const char *end = told + strcspn(told, "< \n");
            uint32_t length = static_cast<uint32_t>(end - told);
            while (frame > 0 && length > 0 && told[length - 1] != ':')
            {
                length--;
            }
            const uint32_t line = length > 0 && frame > 0 ? static_cast<uint32_t>(strtoul(told + length, nullptr, 10)) : 0;
            length -= length > 0 && frame > 0 ? 1 : 0;
            const trap_t stands = trap_frame(context, frame);
            if (frame >= count || !_equal(stands.function, {.data = told, .length = length}) || (line != 0 && stands.position.line != line))
            {
                _add_number(answer, ", its frame ", frame);
                _add(answer, _text_of(" "));
                _add(answer, stands.function);
                _add_number(answer, " at line ", stands.position.line);
                _add(answer, _text_of(", not "));
                _add(answer, {.data = told, .length = static_cast<uint32_t>(strcspn(told, "< \n"))});
                return false;
            }
            told = *end == '<' ? end + 1 : nullptr;
            if (told == nullptr && frame + 1 != count)
            {
                _add_number(answer, ", its frames ", count);
                _add_number(answer, ", not ", uint64_t{frame} + 1);
                return false;
            }
        }
        return true;
    }

    // Holds a run that ended to where the program says its steps stand, and says the first that doesn't hold.
    void _add_steps(answer_t *answer, context_t *context, const entry_t<int32_t()> &entry, const steps_t &told)
    {
        const uint64_t spent_whole = spent(context).steps;
        if (spent_whole != told.count)
        {
            _add_number(answer, ", its steps ", spent_whole);
            _add_number(answer, ", not ", told.count);
            return;
        }
        if (told.trap_line != 0 && trap(context).position.line != told.trap_line)
        {
            _add_number(answer, ", its trap at line ", trap(context).position.line);
            _add_number(answer, ", not ", told.trap_line);
            return;
        }
        if (told.trap_line != 0 && !_add_frames(answer, context, told.trap_frames))
        {
            return;
        }
        for (uint32_t budget = 1; budget < told.count; budget++)
        {
            call_options_t options = {};
            options.step_budget = budget;
            int32_t result = 0;
            const call_status_t status = call(context, options, entry, &result);
            const trap_t ended = trap(context);
            if (status != call_status_t::trapped || !_equal(ended.name, _text_of("budget_exhausted")) || ended.position.line != told.lines[budget] || spent(context).steps != uint64_t{budget} + 1)
            {
                _add_number(answer, ", under a budget of ", budget);
                _add(answer, _text_of(status == call_status_t::trapped ? " " : " no trap "));
                _add(answer, ended.name);
                _add_number(answer, " at line ", ended.position.line);
                _add_number(answer, ", not ", told.lines[budget]);
                _add_number(answer, ", its steps ", spent(context).steps);
                return;
            }
            if (!_add_frames(answer, context, told.frames[budget]))
            {
                _add_number(answer, ", under a budget of ", budget);
                return;
            }
        }
        // The first call that asks for more depth than there is ends the run, before its step.
        for (uint32_t depth = 1; depth < told.deepest; depth++)
        {
            uint32_t ends = 0;
            while (told.levels[ends] <= depth)
            {
                ends++;
            }
            set_limits(context, depth, _STEPS_MOST, 0);
            int32_t result = 0;
            const call_status_t status = call(context, entry, &result);
            const trap_t ended = trap(context);
            const bool right = status == call_status_t::trapped && _equal(ended.name, _text_of("stack_overflow")) && ended.position.line == told.lines[ends] && spent(context).steps == ends;
            if (!right)
            {
                _add(answer, _text_of(status == call_status_t::trapped ? ", " : ", no trap "));
                _add(answer, ended.name);
                _add_number(answer, " at line ", ended.position.line);
                _add_number(answer, ", not ", told.lines[ends]);
                _add_number(answer, ", its steps ", spent(context).steps);
            }
            if (!right || !_add_frames(answer, context, told.frames[ends]))
            {
                _add_number(answer, ", at a depth of ", depth);
                return;
            }
        }
    }

    void _add_run(answer_t *answer, const program_t *program, const steps_t &told)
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
        const entry_t<int32_t()> entry = find_entry<int32_t()>(program, "main");
        const call_status_t status = call(context, entry, &result);
        switch (status)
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
        if (told.count != 0 && (status == call_status_t::returned || status == call_status_t::trapped))
        {
            _add_steps(answer, context, entry, told);
        }
        destroy(context);
    }

    // The program compiled at one level and, compiled, run.
    compiled_t _answer(compiler_t *compiler, modules_t *modules, bool unoptimized, answer_t *answer)
    {
        compile_options_t options = {};
        options.host = _host;
        options.root = modules->modules[0].path;
        options.files = {.user_data = modules, .list = _list, .read = _read};
        options.unoptimized = unoptimized;
        program_t *program = nullptr;
        const compiled_t status = compile(compiler, options, &program);
        switch (status)
        {
            case compiled_t::compiled:
                _add_run(answer, program, _steps_told(modules->modules[modules->count - 1].text.data));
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
    _host = create_host();
    if (_host == nullptr || !add_function(add_module(_host, "outside"), "joined", _joined) || !is_valid(_host))
    {
        printf("pyco-script-answers-host: its own module was refused\n");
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
    destroy(_host);
    return 0;
}
