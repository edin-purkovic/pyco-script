// tools/kernel_listing.cpp - prints each benchmark kernel's optimized bytecode, as the benchmark runner compiles it
// (compile_text, debug info kept, warnings as errors, with hosted.pyco's host), by the disassembler
// (pyco-script/src/bytecode/disassembler.cpp):
//
//     build/release/bin/pyco-script-kernel-listing benchmarks/*/*.pyco
//
// Each file's listing follows a line `==== <its name>`, the file's name without `.pyco`.
// tools/verification/handler_rows.py reads it for each kernel's inner-loop rows, which the handler check's table must
// name (AQ303), and its ctest entry pyco-script-handler-rows runs it. It exits 1 at the first file it cannot read or
// compile.

#include "hosted/hosted.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>
#include <pyco-script/src/bytecode/bytecode.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // The largest kernel read; the benchmarks' are a few kilobytes.
    constexpr size_t _TEXT_MOST = size_t(1) << 20;
    char _text[_TEXT_MOST];

    // The file at `path` listed after its name line; false when it could not be read or did not compile.
    bool _list(const char *path)
    {
        FILE *file = fopen(path, "rb");
        if (file == nullptr)
        {
            printf("pyco-script-kernel-listing: %s could not be read\n", path);
            return false;
        }
        size_t length = fread(_text, 1, _TEXT_MOST, file);
        bool whole = feof(file) != 0;
        fclose(file);
        if (!whole)
        {
            printf("pyco-script-kernel-listing: %s is past %zu bytes\n", path, _TEXT_MOST);
            return false;
        }
        compiler_t *compiler = create_compiler({});
        program_t *program = nullptr;
        compiled_t status = compiler != nullptr ? compile_text(compiler, {.data = _text, .length = static_cast<uint32_t>(length)}, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = true, .compile_time_steps = 0, .host = benchmarks::hosted_host()}, &program)
                                                : compiled_t::none;
        bool listed = false;
        if (status == compiled_t::compiled)
        {
            core::string_builder_t out = {};
            if (bytecode::disassemble(bytecode::program(&program->verified), nullptr, &out))
            {
                const char *slash = strrchr(path, '/');
                const char *name = slash != nullptr ? slash + 1 : path;
                const char *dot = strrchr(name, '.');
                int name_length = static_cast<int>(dot != nullptr ? dot - name : static_cast<ptrdiff_t>(strlen(name)));
                printf("==== %.*s\n%.*s\n", name_length, name, static_cast<int>(out.bytes.count), out.bytes.data);
                listed = true;
            }
            core::destroy(&out);
        }
        else
        {
            // Its diagnostics, so a kernel that does not compile says why.
            text_t diagnostics = compiler != nullptr ? diagnostics_text(compiler) : text_t{};
            printf("pyco-script-kernel-listing: %s did not compile (%u): %.*s\n", path, static_cast<uint32_t>(status), static_cast<int>(diagnostics.length), diagnostics.data);
        }
        destroy(program);
        destroy(compiler);
        return listed;
    }
} // namespace

int main(int count, char **arguments)
{
    for (int index = 1; index < count; index++)
    {
        if (!_list(arguments[index]))
        {
            return 1;
        }
    }
    return count > 1 ? 0 : 1;
}
