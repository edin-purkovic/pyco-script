// api/step_limit_edge.cpp - pyco-script-step-limit-edge: compile-time evaluation's step limit held at the language's
// own value (18, plans/006-abstraction 04 R27, R30), where every other case runs at the tests' lowered limit
// (`compile_options_t::compile_time_steps`). The minimal loop's constant is counted at 1 and 2 iterations through the
// API; at the last count whose steps fit the limit it compiles, and at one iteration more it is E9903. Release alone
// (its ctest entry): each of the two compiles runs about the limit's whole count. Exit 0 and its line when it holds.

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>
#include <pyco-script/src/compile_time/compile_time.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace
{
    using namespace pyco_script;

    struct _compiled_t
    {
        compiled_t ended;
        uint64_t steps;     // the constant's steps, the compile's count
        bool step_limit;    // its listing names E9903, once
    };

    _compiled_t _compile(uint64_t iterations)
    {
        static char text[1024];
        snprintf(text, sizeof text,
                 "work :: function(steps int) int {\n    total := 0\n    for step in 0 ..< steps {\n        total += step %% 7\n    }\n    return total\n}\n\n"
                 "K :: work(%llu)\n\nmain :: function() int {\n    return K\n}\n",
                 static_cast<unsigned long long>(iterations));
        _compiled_t result = {.ended = compiled_t::none, .steps = 0, .step_limit = false};
        compiler_t *compiler = create_compiler();
        if (compiler == nullptr)
        {
            return result;
        }
        program_t *program = nullptr;
        compile_options_t options = {};
        options.required_entry = {.data = "main", .length = 4};
        result.ended = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program);
        result.steps = compiler->constant_steps;
        // The listing is a text of its length, with no zero after it.
        text_t written = diagnostics_text(compiler);
        core::string_view_t listing = {written.data, written.length};
        uint32_t at = 0;
        bool limit = core::find_bytes(listing, core::text("error E9903"), &at);
        core::string_view_t after = limit ? core::slice(listing, at + 1, listing.length) : core::string_view_t{};
        result.step_limit = limit && !core::find_bytes(after, core::text("error E"), &at) && core::find_bytes(listing, core::text("step limit"), &at);
        if (program != nullptr)
        {
            destroy(program);
        }
        destroy(compiler);
        return result;
    }
} // namespace

int main()
{
    // Its setup's steps and its steps an iteration, from two counts the limit is far above.
    _compiled_t one = _compile(1);
    _compiled_t two = _compile(2);
    if (one.ended != compiled_t::compiled || two.ended != compiled_t::compiled || two.steps <= one.steps)
    {
        printf("pyco-script-step-limit-edge: the loop did not compile at 1 and 2 iterations (%u, %u)\n", static_cast<unsigned>(one.ended), static_cast<unsigned>(two.ended));
        return 1;
    }
    uint64_t iteration = two.steps - one.steps;
    uint64_t setup = one.steps - iteration;
    uint64_t last = (compile_time::STEPS - setup) / iteration;
    _compiled_t within = _compile(last);
    _compiled_t past = _compile(last + 1);
    bool held = within.ended == compiled_t::compiled && within.steps == setup + last * iteration && within.steps <= compile_time::STEPS &&
                past.ended == compiled_t::failed && past.step_limit;
    printf("pyco-script-step-limit-edge: the limit %llu, the loop's setup %llu and %llu an iteration; %llu iterations, %llu steps, %s; %llu, %s: %s\n",
           static_cast<unsigned long long>(compile_time::STEPS), static_cast<unsigned long long>(setup), static_cast<unsigned long long>(iteration),
           static_cast<unsigned long long>(last), static_cast<unsigned long long>(within.steps), within.ended == compiled_t::compiled ? "compiled" : "NOT COMPILED",
           static_cast<unsigned long long>(last + 1), past.step_limit ? "E9903" : "NOT E9903", held ? "held" : "NOT HELD");
    return held ? 0 : 1;
}
