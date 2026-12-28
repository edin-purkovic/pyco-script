// tests/readme/readme.cpp - holds the README's programs and reports to the library (plans/007-boundary 07-2), through
// pyco_script.h alone, as a reader of the README would try them:
//
//     pyco-script-readme-check <README.md> <a program for each report>...
//
// - Each ```pyco block compiles. One with a `main` runs, and the block's last line, a comment, is what it returns:
//   `# 25097`, `# "2 shapes cover 12.0 units"`. A `main` that gives anything but an `int` or a `string` fails here.
// - Each ```text block is a report: what the compiler says of the program given for it, in order, or, when that one
//   compiles, how its run traps. The block that follows a ```cpp one is that program's output, which
//   cmake/pyco_script_compare_output.cmake holds.
//
// Whatever differs is named by its line, `README.md:27: returns "7", the README says "8"`, and the exit status is 1.

#include <pyco-script/pyco_script.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    constexpr size_t _TEXT_MOST = size_t(1) << 18;
    constexpr uint32_t _PRINTED_MOST = 1024;

    struct file_t
    {
        char bytes[_TEXT_MOST + 1];
        text_t text;
    };

    file_t _readme;
    file_t _program;

    // A fenced block: the word after its fence, its lines between the fences, and the first one's line in the file.
    struct block_t
    {
        text_t kind;
        text_t text;
        uint32_t line;
    };

    struct reader_t
    {
        const char *at;
        const char *end;
        uint32_t line; // of `at`, from 1
    };

    // What a program printed, or the report it ended with.
    struct printed_t
    {
        char bytes[_PRINTED_MOST];
        uint32_t length;
    };

    uint32_t _failures;

    bool _equal(text_t left, text_t right)
    {
        return left.length == right.length && (left.length == 0 || memcmp(left.data, right.data, left.length) == 0);
    }

    text_t _text_of(const char *text)
    {
        return {.data = text, .length = static_cast<uint32_t>(strlen(text))};
    }

    bool _read(const char *path, file_t *file)
    {
        FILE *in = fopen(path, "rb");
        if (in == nullptr)
        {
            return false;
        }
        size_t length = fread(file->bytes, 1, _TEXT_MOST, in);
        bool whole = feof(in) != 0;
        fclose(in);
        file->text = {.data = file->bytes, .length = static_cast<uint32_t>(length)};
        return whole;
    }

    // The next line, without its end; false at the file's end.
    bool _next_line(reader_t *reader, text_t *line)
    {
        if (reader->at == reader->end)
        {
            return false;
        }
        const char *begin = reader->at;
        while (reader->at != reader->end && *reader->at != '\n')
        {
            reader->at++;
        }
        *line = {.data = begin, .length = static_cast<uint32_t>(reader->at - begin)};
        if (reader->at != reader->end)
        {
            reader->at++;
        }
        reader->line++;
        return true;
    }

    bool _is_fence(text_t line)
    {
        return line.length >= 3 && memcmp(line.data, "```", 3) == 0;
    }

    // The next fenced block; false when there is none.
    bool _next_block(reader_t *reader, block_t *block)
    {
        text_t line = {};
        do
        {
            if (!_next_line(reader, &line))
            {
                return false;
            }
        } while (!_is_fence(line));
        block->kind = {.data = line.data + 3, .length = line.length - 3};
        block->line = reader->line;
        const char *begin = reader->at;
        const char *end = begin;
        while (_next_line(reader, &line) && !_is_fence(line))
        {
            end = line.data + line.length;
        }
        block->text = {.data = begin, .length = static_cast<uint32_t>(end - begin)};
        return true;
    }

    void _add(printed_t *printed, text_t text)
    {
        uint32_t room = _PRINTED_MOST - printed->length;
        uint32_t length = text.length < room ? text.length : room;
        if (length != 0)
        {
            memcpy(printed->bytes + printed->length, text.data, length);
            printed->length += length;
        }
    }

    // `text` without the line ends after its last line.
    text_t _trimmed(text_t text)
    {
        while (text.length != 0 && text.data[text.length - 1] == '\n')
        {
            text.length--;
        }
        return text;
    }

    void _hold(uint32_t line, const char *what, text_t came, text_t written)
    {
        if (!_equal(came, written))
        {
            _failures++;
            printf("README.md:%u: %s \"%.*s\", the README says \"%.*s\"\n", line, what, static_cast<int>(came.length), came.data, static_cast<int>(written.length), written.data);
        }
    }

    enum class ended_t : uint32_t
    {
        no_main = 0, // the program declares none, so nothing ran
        unread,      // its `main` gives what this doesn't read, so nothing ran
        ran,
        not_compiled,
    };

    bool _declares_main(const program_t *program)
    {
        for (uint32_t index = 0; index < declaration_count(program); index++)
        {
            declaration_t declared = declaration_at(program, index);
            if (declared.kind == declared_t::function && _equal(declared.name, _text_of("main")))
            {
                return true;
            }
        }
        return false;
    }

    // What `main` returned, as the README's comments write it, or the trap that ended it.
    ended_t _run(const program_t *program, printed_t *printed)
    {
        context_t *context = create_context();
        const entry_t<string_t()> text_main = find_entry<string_t()>(program, "main");
        const entry_t<int32_t()> number_main = find_entry<int32_t()>(program, "main");
        if (!text_main && !number_main)
        {
            destroy(context);
            return _declares_main(program) ? ended_t::unread : ended_t::no_main;
        }
        call_status_t status = call_status_t::none;
        if (text_main)
        {
            string_t result = {};
            status = call(context, text_main, &result);
            if (status == call_status_t::returned)
            {
                _add(printed, _text_of("\""));
                _add(printed, text_of(result));
                _add(printed, _text_of("\""));
            }
        }
        else
        {
            int32_t result = 0;
            status = call(context, number_main, &result);
            if (status == call_status_t::returned)
            {
                char number[16];
                snprintf(number, sizeof(number), "%d", result);
                _add(printed, _text_of(number));
            }
        }
        if (status == call_status_t::trapped)
        {
            _add(printed, _trimmed(render_trap(context)));
        }
        destroy(context);
        return ended_t::ran;
    }

    // The program compiled, and its `main` run: what it returned, or the report of what stopped it.
    ended_t _report(text_t source, printed_t *printed)
    {
        compiler_t *compiler = create_compiler();
        program_t *program = nullptr;
        ended_t ended = ended_t::not_compiled;
        if (compile_text(compiler, source, {}, &program) == compiled_t::compiled)
        {
            ended = _run(program, printed);
        }
        else
        {
            _add(printed, _trimmed(diagnostics_text(compiler)));
        }
        destroy(program);
        destroy(compiler);
        return ended;
    }

    // A program's last line, when that is a comment: what it says, and its line in the README.
    bool _last_comment(block_t block, text_t *said, uint32_t *line)
    {
        reader_t reader = {.at = block.text.data, .end = block.text.data + block.text.length, .line = block.line};
        text_t last = {};
        while (_next_line(&reader, &last))
        {
            *line = reader.line - 1;
        }
        if (last.length < 2 || memcmp(last.data, "# ", 2) != 0)
        {
            return false;
        }
        *said = {.data = last.data + 2, .length = last.length - 2};
        return true;
    }

    void _hold_program(block_t block)
    {
        printed_t printed = {};
        const ended_t ended = _report(block.text, &printed);
        text_t came = {.data = printed.bytes, .length = printed.length};
        text_t written = {};
        uint32_t line = block.line;
        switch (ended)
        {
        case ended_t::no_main:
            break;
        case ended_t::unread:
            _failures++;
            printf("README.md:%u: its `main` gives no `int` and no `string`, the two this check reads, so it didn't run\n", block.line);
            break;
        case ended_t::not_compiled:
            _failures++;
            printf("README.md:%u: doesn't compile: %.*s\n", block.line, static_cast<int>(came.length), came.data);
            break;
        case ended_t::ran:
            if (_last_comment(block, &written, &line))
            {
                _hold(line, "returns", came, written);
                break;
            }
            _failures++;
            printf("README.md:%u: the program's last line doesn't say what it returns: %.*s\n", line, static_cast<int>(came.length), came.data);
            break;
        }
    }
} // namespace

int main(int argument_count, char **arguments)
{
    if (argument_count < 2 || !_read(arguments[1], &_readme))
    {
        printf("pyco-script-readme-check <README.md> <a program for each report>...\n");
        return 2;
    }
    reader_t reader = {.at = _readme.text.data, .end = _readme.text.data + _readme.text.length, .line = 1};
    block_t block = {};
    bool follows_cpp = false;
    int next = 2;
    uint32_t programs = 0;
    uint32_t reports = 0;
    while (_next_block(&reader, &block))
    {
        if (_equal(block.kind, _text_of("pyco")))
        {
            programs++;
            _hold_program(block);
        }
        else if (_equal(block.kind, _text_of("text")) && !follows_cpp)
        {
            reports++;
            if (next == argument_count || !_read(arguments[next], &_program))
            {
                _failures++;
                printf("README.md:%u: a report with no program given for it\n", block.line);
            }
            else
            {
                printed_t printed = {};
                static_cast<void>(_report(_program.text, &printed));
                _hold(block.line, "the library says", {.data = printed.bytes, .length = printed.length}, _trimmed(block.text));
                next++;
            }
        }
        follows_cpp = _equal(block.kind, _text_of("cpp"));
    }
    if (next != argument_count || programs == 0)
    {
        _failures++;
        printf("README.md: %u programs and %u reports, and %d programs were given for reports\n", programs, reports, argument_count - 2);
    }
    printf("pyco-script-readme-check: %u programs, %u reports, %u wrong\n", programs, reports, _failures);
    return _failures == 0 ? 0 : 1;
}
