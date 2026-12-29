// api/compiler.cpp - the compiler context of the public API (pyco-script/pyco_script.h, plans/003 09 R6, R13): a
// program compiled from the host's files through every stage, the resolver and the checker, the IR, its passes and
// codegen, in Pyco Script's float environment, and the compile's diagnostics, read as structs or rendered.
// api_calls.cpp runs what it compiles.

#include "api.h"

#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/core/float_environment.h>

#include <string.h>

namespace pyco_script
{
    // What the resolver's source reads through: the host's files, copied into the compiler's arena as they are
    // given, and the paths a listing is collecting.
    struct _reading_t
    {
        compiler_t *compiler;
        const source_files_t *files;
        core::array_t<core::string_view_t> *paths;
    };

    static bool _copy(compiler_t *compiler, text_t given, core::string_view_t *copy)
    {
        *copy = {};
        if (given.length == 0)
        {
            return true;
        }
        char *bytes = given.data ? static_cast<char *>(core::allocate(&compiler->files, given.length, 1)) : nullptr;
        if (!bytes)
        {
            compiler->refused = compiler->refused || given.data != nullptr;
            return false;
        }
        memcpy(bytes, given.data, given.length);
        *copy = {.data = bytes, .length = given.length};
        return true;
    }

    // A listed path, kept. A refusal is the compiler's as well as `found`'s answer, so a host that goes on listing past
    // a false still has the compile refused, never a module missing from its directory (plans/003 10, AQ34's class).
    static bool _found(void *list, text_t path)
    {
        _reading_t *reading = static_cast<_reading_t *>(list);
        core::string_view_t copy = {};
        if (!_copy(reading->compiler, path, &copy))
        {
            return false;
        }
        if (!core::push(reading->paths, copy))
        {
            reading->compiler->refused = true;
            return false;
        }
        return true;
    }

    static bool _list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
    {
        _reading_t *reading = static_cast<_reading_t *>(user_data);
        if (!reading->files->list)
        {
            return true;
        }
        reading->paths = paths;
        return reading->files->list(reading->files->user_data, api::text(directory), reading, _found);
    }

    static bool _read(void *user_data, core::string_view_t path, core::string_view_t *text)
    {
        _reading_t *reading = static_cast<_reading_t *>(user_data);
        text_t given = {};
        return reading->files->read && reading->files->read(reading->files->user_data, api::text(path), &given) && _copy(reading->compiler, given, text);
    }

    // The compiler as a new compile finds it: the last compile's sources, model, IR and diagnostics given back.
    static void _reset(compiler_t *compiler)
    {
        const allocator_t *allocator = compiler->allocator;
        ir::destroy(&compiler->ir);
        semantic::destroy(&compiler->model);
        semantic::destroy(&compiler->program);
        diagnostics::destroy(&compiler->diagnostics);
        core::destroy(&compiler->interner);
        source::destroy(&compiler->registry);
        core::reset(&compiler->files);
        compiler->registry = {.allocator = allocator};
        compiler->interner = {.allocator = allocator};
        compiler->diagnostics = {.allocator = allocator};
        compiler->program = {.allocator = allocator};
        compiler->model = {.allocator = allocator};
        compiler->ir = {.allocator = allocator, .functions = {.allocator = allocator}, .types = {.allocator = allocator}, .modes = {.allocator = allocator}, .module_paths = {.allocator = allocator}, ._by_symbol = {.allocator = allocator}, .entry = -1};
        core::clear(&compiler->text);
        core::clear(&compiler->json);
        core::clear(&compiler->fault);
        compiler->unsupported = {};
        compiler->refused = false;
        compiler->constant_steps = 0;
    }

    static compiled_t _compile(compiler_t *compiler, const compile_options_t &options, program_t **program)
    {
        _reset(compiler);
        const allocator_t *allocator = compiler->allocator;
        // The host closed first, so what is read here is what every later compile reads (plans/007-boundary 01 Q2).
        host::declarations_t declared = {};
        if (options.host)
        {
            host::close(&options.host->registry);
            if (!host::is_valid(&options.host->registry))
            {
                return compiled_t::bad_host;
            }
            declared = host::declarations(&options.host->registry);
        }
        _reading_t reading = {.compiler = compiler, .files = &options.files, .paths = nullptr};
        semantic::resolver_source_t source = {.user_data = &reading, .list = _list, .read = _read, .host = options.host ? &declared : nullptr};
        bool kept = semantic::resolve(source, api::view(options.root), &compiler->registry, &compiler->interner, &compiler->diagnostics, &compiler->program);
        // A constant's run (plans/006-abstraction 04 R18): the compile's compile-time state, its runner handed to the
        // check and the state gone once the check returns.
        compile_time::state_t running = compile_time::state(allocator, &compiler->program, &compiler->registry, 0, compiler->growth, options.compile_time_steps);
        kept = kept && semantic::check(&compiler->program, &compiler->registry, &compiler->interner, &compiler->diagnostics, &compiler->model, {.expected = declared.expected, .map_seed = 0, .plant_instance_report = false, .runner = compile_time::runner(&running), .layouts = {}, .unlisted = options.without_declarations});
        compiler->constant_steps = running.steps_run;
        kept = kept && (!compiler->model.run_faulted || core::append(&compiler->fault, core::view(&running.fault)));
        compile_time::destroy(&running);
        // An error the list could not keep still counts (`has_errors`, AQ31). The early stop is `out_of_memory`: any
        // refusal the list remembers, a warning's or an addition's, so nothing is built past a list that is short, and
        // the compile is refused below (plans/003 10 R7).
        bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);
        // E9908 is the builder's, and E9909 to E9913 codegen's, each reported before the list is finished. A build that
        // faulted is ours, never a refusal (AQ469).
        ir::built_t built = kept && clean ? ir::build_program(&compiler->model, &compiler->program, &compiler->registry, &compiler->diagnostics, &compiler->ir, {.map_seed = 0, .whole_limits = {}, .unlisted = options.without_declarations}) : ir::built_t::built;
        kept = kept && built != ir::built_t::refused;
        clean = clean && kept && built == ir::built_t::built && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);
        // Each function verified as built, then optimized, its passes verifying it after each (plans/003 06). At the
        // optimized level each is copied first, as built, so codegen decides every limit on that form, as at O0, and
        // whether a program compiles never depends on the level (005/05 AQ136, D6).
        // The program's tables first, its method tables and its struct constants, each once (006/02 R3, 005/06 R36,
        // AQ180 (c)).
        ir::verified_t held = clean ? ir::verify_program(&compiler->ir, &compiler->fault) : ir::verified_t::held;
        core::array_t<ir::function_t> plain = {.allocator = allocator};
        bool copied = options.unoptimized || !clean || core::resize(&plain, compiler->ir.functions.count);
        uint32_t plain_count = 0;
        for (uint32_t function = 0; clean && copied && held == ir::verified_t::held && function < compiler->ir.functions.count; function++)
        {
            held = ir::verify(&compiler->ir, function, &compiler->fault);
            if (held == ir::verified_t::held && !options.unoptimized)
            {
                copied = ir::copy_function(&plain.data[function], &compiler->ir.functions.data[function], allocator);
                plain_count += copied ? 1 : 0;
                held = copied ? ir::optimize(&compiler->ir, function, &compiler->fault) : held;
            }
        }
        compiler->refused = compiler->refused || !copied;
        bytecode::verified_program_t verified = {};
        codegen::generated_t generated = codegen::generated_t::generated;
        if (clean && copied && held == ir::verified_t::held)
        {
            generated = codegen::generate(allocator, &compiler->ir, &compiler->registry, &compiler->diagnostics, &verified, &compiler->fault,
                                          {.debug = !options.without_debug_info, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .stretches = options.work_budgets, .unoptimized = {.data = plain.data, .count = options.unoptimized ? 0u : plain_count}});
        }
        for (uint32_t function = 0; function < plain_count; function++)
        {
            ir::_destroy_body(&plain.data[function]);
        }
        core::destroy(&plain);
        // A diagnostic the list could not keep is lost, so a compile that refused one is refused, never a program whose
        // diagnostics are short.
        kept = kept && diagnostics::finish(&compiler->diagnostics, &compiler->registry, {.warnings_as_errors = options.warnings_as_errors}) && !diagnostics::out_of_memory(&compiler->diagnostics);
        compiled_t compiled = compiled_t::compiled;
        if (!kept || compiler->refused || held == ir::verified_t::refused || generated == codegen::generated_t::refused)
        {
            compiled = compiled_t::refused;
        }
        else if (built == ir::built_t::faulted)
        {
            compiler->fault.bytes.count = 0;
            compiled = core::append(&compiler->fault, core::text("the IR builder met a model it cannot lower: a gap the checker left (AQ294, AQ469)")) ? compiled_t::faulted : compiled_t::refused;
        }
        else if (held == ir::verified_t::violated || generated == codegen::generated_t::faulted)
        {
            compiled = compiled_t::faulted;
        }
        else if (compiler->model.status == semantic::status_t::faulted)
        {
            // The checker's own fault (AQ271): no error reported, its model holding the error type, so nothing was
            // built; or a constant's run's, its reason above where the run gave one (AQ648).
            const char *why = compiler->model.run_faulted ? "a constant's run met a model the IR builder cannot lower: a gap the checker left" : "the checker left an error unreported: a type in error with no diagnostic (V3)";
            compiled = compiler->fault.bytes.count > 0 || core::append(&compiler->fault, core::text(why)) ? compiled_t::faulted : compiled_t::refused;
        }
        else if (compiler->model.status == semantic::status_t::unsupported)
        {
            compiler->unsupported = semantic::feature_name(compiler->model.feature);
            compiled = compiled_t::unsupported;
        }
        else if (diagnostics::has_errors(&compiler->diagnostics))
        {
            compiled = compiled_t::failed;
        }
        if (compiled != compiled_t::compiled)
        {
            bytecode::destroy(&verified);
            return compiled;
        }
        if (!host::give_functions(&verified, options.host ? &declared : nullptr, allocator))
        {
            bytecode::destroy(&verified);
            return compiled_t::refused;
        }
        program_t *made = api::make_program(allocator, &verified);
        if (!made)
        {
            return compiled_t::refused;
        }
        *program = made;
        return compiled;
    }

    static position_t _position(const source::registry_t *registry, source::range_t range)
    {
        uint32_t file = 0;
        if (!source::file_of(registry, range.start, &file))
        {
            return {};
        }
        source::position_t start = source::position(registry, range.start);
        source::position_t end = source::position(registry, range.end);
        return {.file = api::text(source::file(registry, start.file).path), .line = start.line, .column = start.column, .end_line = end.line, .end_column = end.column};
    }

    compiler_t *create_compiler(const compiler_options_t &options)
    {
        const allocator_t *allocator = options.allocator;
        compiler_t *compiler = static_cast<compiler_t *>(core::allocate(allocator, sizeof(compiler_t), alignof(compiler_t)));
        if (compiler)
        {
            *compiler = {.allocator = allocator,
                         .files = {.parent = allocator},
                         .registry = {.allocator = allocator},
                         .interner = {.allocator = allocator},
                         .diagnostics = {.allocator = allocator},
                         .program = {.allocator = allocator},
                         .model = {.allocator = allocator},
                         .ir = {.allocator = allocator, .functions = {.allocator = allocator}, .types = {.allocator = allocator}, .modes = {.allocator = allocator}, .module_paths = {.allocator = allocator}, ._by_symbol = {.allocator = allocator}, .entry = -1},
                         .text = {.bytes = {.allocator = allocator}},
                         .json = {.bytes = {.allocator = allocator}},
                         .fault = {.bytes = {.allocator = allocator}},
                         .unsupported = {},
                         .refused = false,
                         .growth = {}};
        }
        return compiler;
    }

    void api::grow_tested(compiler_t *compiler, const codegen::grown_options_t &options)
    {
        compiler->growth = options;
    }

    void destroy(compiler_t *compiler)
    {
        if (!compiler)
        {
            return;
        }
        _reset(compiler);
        core::destroy(&compiler->files);
        core::destroy(&compiler->text.bytes);
        core::destroy(&compiler->json.bytes);
        core::destroy(&compiler->fault.bytes);
        ir::destroy(&compiler->ir);
        semantic::destroy(&compiler->model);
        semantic::destroy(&compiler->program);
        diagnostics::destroy(&compiler->diagnostics);
        core::destroy(&compiler->interner);
        source::destroy(&compiler->registry);
        core::free(compiler->allocator, compiler, sizeof(compiler_t), alignof(compiler_t));
    }

    compiled_t compile(compiler_t *compiler, const compile_options_t &options, program_t **program)
    {
        // A float the compiler folds is computed in Pyco Script's environment, whatever the host's, as a run computes
        // it (R13): 03 holds a folded constant bit-identical to the same expression run.
        core::float_environment_t entered = core::enter_float_environment();
        compiled_t compiled = _compile(compiler, options, program);
        core::leave_float_environment(entered);
        compiler->program.source = {}; // the host's files and declarations, which last no longer than the compile
        if (compiled == compiled_t::refused || compiled == compiled_t::bad_host)
        {
            diagnostics::finish_empty(&compiler->diagnostics); // whichever stage was refused, so no reader meets half a list
        }
        return compiled;
    }

    // One text as a host's files (R16): its root file alone, listed in its own directory.
    struct _one_text_t
    {
        text_t path;
        text_t text;
    };

    static bool _same(text_t first, text_t second)
    {
        return first.length == second.length && (first.length == 0 || memcmp(first.data, second.data, first.length) == 0);
    }

    static bool _list_one(void *user_data, text_t directory, void *list, bool (*found)(void *list, text_t path))
    {
        const _one_text_t *one = static_cast<const _one_text_t *>(user_data);
        uint32_t slash = 0;
        for (uint32_t index = 0; index < one->path.length; index++)
        {
            slash = one->path.data[index] == '/' ? index + 1 : slash;
        }
        text_t own = {.data = one->path.data, .length = slash > 0 ? slash - 1 : 0};
        return !_same(own, directory) || found(list, one->path);
    }

    static bool _read_one(void *user_data, text_t path, text_t *text)
    {
        const _one_text_t *one = static_cast<const _one_text_t *>(user_data);
        *text = one->text;
        return _same(path, one->path);
    }

    compiled_t compile_text(compiler_t *compiler, text_t text, const compile_options_t &options, program_t **program)
    {
        _one_text_t one = {.path = options.root.length > 0 ? options.root : api::text(core::text("main.pyco")), .text = text};
        compile_options_t given = options;
        given.root = one.path;
        given.files = {.user_data = &one, .list = _list_one, .read = _read_one};
        return compile(compiler, given, program);
    }

    uint32_t diagnostic_count(const compiler_t *compiler)
    {
        return diagnostics::count(&compiler->diagnostics);
    }

    diagnostic_t diagnostic(const compiler_t *compiler, uint32_t index)
    {
        // A host's index past the list is its error, a value (V8): no diagnostic.
        if (index >= diagnostic_count(compiler))
        {
            return {};
        }
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&compiler->diagnostics, index);
        return {.code = api::text(diagnostics::code_text(shown.code)),
                .severity = shown.severity == diagnostics::severity_t::error ? severity_t::error : severity_t::warning,
                .position = _position(&compiler->registry, shown.range),
                .message = api::text(shown.message)};
    }

    text_t diagnostics_text(compiler_t *compiler)
    {
        core::clear(&compiler->text);
        return diagnostics::render_text(&compiler->diagnostics, &compiler->registry, &compiler->text) ? api::text(core::view(&compiler->text)) : text_t{};
    }

    text_t diagnostics_json(compiler_t *compiler)
    {
        core::clear(&compiler->json);
        return diagnostics::render_json(&compiler->diagnostics, &compiler->registry, &compiler->json) ? api::text(core::view(&compiler->json)) : text_t{};
    }

    text_t unsupported_feature(const compiler_t *compiler)
    {
        return api::text(compiler->unsupported);
    }

    text_t fault(const compiler_t *compiler)
    {
        return api::text(core::view(&compiler->fault));
    }

    // The last hold on a program gone, on whichever thread held it last.
    static void _let_go(bytecode::holds_t *holds)
    {
        static_assert(__builtin_offsetof(program_t, holds) == 0, "a program's holds stand first, at its own address");
        program_t *program = reinterpret_cast<program_t *>(holds);
        bytecode::destroy(&program->verified);
        core::destroy(&program->defaults);
        core::free(program->allocator, program, sizeof(program_t), alignof(program_t));
    }

    program_t *api::make_program(const allocator_t *allocator, bytecode::verified_program_t *verified)
    {
        program_t *made = static_cast<program_t *>(core::allocate(allocator, sizeof(program_t), alignof(program_t)));
        if (!made)
        {
            bytecode::destroy(verified);
            return nullptr;
        }
        *made = {.holds = {.count = 1, .let_go = _let_go}, .allocator = allocator, .verified = *verified, .defaults = {}};
        if (!api::read_defaults(allocator, bytecode::program(verified), &made->defaults))
        {
            core::destroy(&made->defaults);
            core::free(allocator, made, sizeof(program_t), alignof(program_t));
            bytecode::destroy(verified);
            return nullptr;
        }
        made->verified._holds = &made->holds;
        *verified = {};
        return made;
    }

    void destroy(program_t *program)
    {
        if (program)
        {
            bytecode::let_go(&program->verified); // the host's own hold
        }
    }
} // namespace pyco_script
