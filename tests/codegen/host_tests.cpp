// tests/codegen/host_tests.cpp - a host's functions below the checker (plans/007-boundary 02): IR built by hand over a
// compiled program, as the builder will make it, its calls through the IR verifier, the dump, the interpreter, codegen,
// the bytecode verifier and both engines, over hosts drawn anew, at O0 and optimized.

#include "programs.h"

#include "differential/drawn_host.h"
#include "differential/host_bridge.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// Each function but the last two stands for one of the host's, by its name, in their order; `shown` writes a value of
// each type, so the program has its text type.
static const char HOSTED_TEXT[] = "both :: function(a int, b bool) (int, bool) {\n    return a, b\n}\n\n"
                                  "list :: function(&mutable values []int, extra ?int) ?int {\n    values.push(1)\n    return extra\n}\n\n"
                                  "moved :: function(v vec3, &mutable w vec3) vec3 {\n    w = v\n    return v\n}\n\n"
                                  "named :: function(&label string, &mutable count int) string {\n    count += 1\n    return label\n}\n\n"
                                  "seen :: function(&mutable values span[int]) int {\n    values[0] = 4\n    return values.length()\n}\n\n"
                                  "table :: function(m [string: int], &mutable h [2]int) (string, [string: int]) {\n    h[0] = 2\n    return \"\", m\n}\n\n"
                                  "tick :: function() {\n}\n\n"
                                  "again :: function(n int, c bool) int {\n    sum := n\n    for turn in 0 ..< 4 {\n        d, e := both(turn, c)\n        tick()\n        sum = wrapping_add(sum, if e then d else 1)\n    }\n    return sum\n}\n\n"
                                  "shown :: function(a int, b bool, c string, d []int, e ?int, f vec3, g [string: int], h [2]int, &i span[int]) string {\n"
                                  "    return \"{a} {b} {c} {d} {e} {f} {g} {h} {i}\"\n}\n\n"
                                  "main :: function() string {\n    a, b := both(3, true)\n    values := [1, 2, 3]\n    extra := list(&mutable values, none)\n"
                                  "    extra = list(&mutable values, extra)\n    w := vec3(1.0, 2.0, 3.0)\n    v := moved(w, &mutable w)\n    label := named(\"a label\", &mutable a)\n"
                                  "    for turn in 0 ..< 3 {\n        label = named(label, &mutable a)\n        tick()\n    }\n    h := [2]int{}\n"
                                  "    a = wrapping_add(a, seen(&mutable h))\n    a = wrapping_add(a, seen(&mutable values))\n    text, g := table([\"one\": 1], &mutable h)\n    text, g = table(g, &mutable h)\n    a = wrapping_add(a, again(2, b))\n"
                                  "    return shown(a, b, label + text, values, extra, v + w, g, h, values)\n}\n";
static const char *const HOSTED[] = {"both", "list", "moved", "named", "seen", "table", "tick"};

// The function named `name`, or the program's count.
static uint32_t _function_named(const built_program_t *built, const char *name)
{
    uint32_t index = 0;
    while (index < built->ir.functions.count && !core::equal(source::text(&built->registry, built->ir.functions.data[index].name), core::text(name)))
    {
        index++;
    }
    return index;
}

static bool _append_names(ir::program_t *program, const char *module, const char *name)
{
    bool kept = true;
    for (const char *from = module; *from != 0 && kept; from++)
    {
        kept = core::push(&program->host_names, *from);
    }
    for (const char *from = name; *from != 0 && kept; from++)
    {
        kept = core::push(&program->host_names, *from);
    }
    return kept;
}

// Each of HOSTED made a function of the host's module `test`, which may raise both its traps, and each call of it one
// of the host's; with `nests`, each may call script (20, "Nested entries").
static bool _hosted(built_program_t *built, bool nests = false)
{
    ir::program_t *program = &built->ir;
    static const char *const TRAPS[] = {"lost", "refused"};
    bool kept = true;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(HOSTED) && kept; index++)
    {
        uint32_t standing = _function_named(built, HOSTED[index]);
        if (standing == program->functions.count)
        {
            printf("no function %s\n", HOSTED[index]);
            return false;
        }
        const ir::signature_t signature = program->functions.data[standing].signature;
        ir::host_function_t row = {.names_first = program->host_names.count, .module_length = 4, .name_length = static_cast<uint32_t>(strlen(HOSTED[index])), .type_text = UINT32_MAX, .signature = signature,
                                   .effect = nests ? bytecode::host_effect_t::may_call_script : bytecode::host_effect_t::writes, .first_text = program->host_function_texts.count, .first_trap = program->host_function_traps.count, .trap_count = 2};
        for (uint32_t value = 0; value < signature.parameter_count + signature.result_count - signature.write_back_count && kept; value++)
        {
            ir::type_t type = program->types.data[signature.first_type + value];
            uint32_t text = 0;
            while (text < program->text_types.count && !(ir::same(program->text_types.data[text].type, type) && program->text_types.data[text].kind != ir::text_kind_t::payload))
            {
                text++;
            }
            if (text == program->text_types.count)
            {
                printf("no text type for value %u of %s\n", value, HOSTED[index]);
                return false;
            }
            kept = core::push(&program->host_function_texts, text);
        }
        kept = kept && core::push(&program->host_function_traps, 0u) && core::push(&program->host_function_traps, 1u) && _append_names(program, "test", HOSTED[index]) && core::push(&program->host_functions, row);
        for (uint32_t function = 0; function < program->functions.count; function++)
        {
            core::array_t<ir::instruction_t> &rows = program->functions.data[function].instructions;
            for (uint32_t at = 0; at < rows.count; at++)
            {
                if (rows.data[at].opcode == ir::opcode_t::call && rows.data[at].immediate == standing)
                {
                    rows.data[at].opcode = ir::opcode_t::host_call;
                    rows.data[at].immediate = index;
                }
            }
        }
    }
    for (uint32_t trap = 0; trap < PYCO_SCRIPT_COUNT_OF(TRAPS) && kept; trap++)
    {
        ir::host_trap_t row = {.names_first = program->host_names.count, .module_length = 4, .name_length = static_cast<uint32_t>(strlen(TRAPS[trap]))};
        kept = _append_names(program, "test", TRAPS[trap]) && core::push(&program->host_traps, row);
    }
    return kept;
}

static bool _give(bytecode::verified_program_t *program, void *user)
{
    differential::give_drawn_host(program, static_cast<const differential::drawn_host_t *>(user));
    return true;
}

// Whether `text` holds `line`; printed when it does not.
static bool _holds(core::string_view_t text, const char *line)
{
    uint32_t length = static_cast<uint32_t>(strlen(line));
    for (uint32_t at = 0; at + length <= text.length; at++)
    {
        if (memcmp(text.data + at, line, length) == 0)
        {
            return true;
        }
    }
    printf("not held: %s\n", line);
    return false;
}

void a_hosts_calls_lower_from_the_ir_as_they_run_there(test::context_t *context)
{
    // The program above, its calls the host's, over 300 hosts a level: right answers in one run of two, and in the
    // other now and then a wrong value or a call broken, so entries end each way there is. No pass drops a call or
    // moves one past another, or the engines, each called as its own form says, would part.
    test::random_t random = {.state = test::seed(context)};
    uint32_t ended[4] = {}; // returned, a trap of the host's, a breach, out of memory
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        build_text(context->allocator, HOSTED_TEXT, &built);
        if (!built.built)
        {
            for (uint32_t index = 0; index < diagnostics::count(&built.diagnostics); index++)
            {
                core::string_view_t code = diagnostics::code_text(diagnostics::diagnostic(&built.diagnostics, index).code);
                source::position_t position = source::position(&built.registry, diagnostics::diagnostic(&built.diagnostics, index).range.start);
                printf("not built: %.*s at %u:%u\n", static_cast<int>(code.length), code.data, position.line, position.column);
            }
        }
        PYCO_SCRIPT_REQUIRE(context, built.built && _hosted(&built));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = ir::verify_program(&built.ir, &message) == ir::verified_t::held;
        for (uint32_t index = 0; index < built.ir.functions.count && held; index++)
        {
            held = ir::verify(&built.ir, index, &message) == ir::verified_t::held;
        }
        ir::capabilities_t found = {};
        held = held && (level == 0 || optimize_program(&built)) && ir::check_capabilities(&built.ir, ir::CAPABILITIES_BYTECODE & ~ir::CAPABILITY_HOST, &found) && found.lacking == ir::CAPABILITY_HOST;
        if (!held)
        {
            printf("a host's calls, level %u: %.*s\n", level, static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::string_builder_t dump = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_CHECK(context, ir_dump(&built, &dump) && _holds(core::view(&dump), "host_call test.both(") && _holds(core::view(&dump), "host_call test.tick()"));
        const interpreter::limits_t limits = {.recursion_limit = 16, .step_budget = 10000};
        for (uint32_t run = 0; run < 300 && held; run++)
        {
            differential::drawn_host_t host = {.seed = test::next(&random), .wrong_values = run % 2 == 0 ? 0u : 4u, .broken_calls = run % 2 == 0 ? 0u : 16u};
            bytecode::trap_t trap = bytecode::trap_t::none;
            differential::compared_host_t hosted = {.give = _give, .begin = nullptr, .alike = nullptr, .keep = nullptr, .as_kept = nullptr, .user = &host, .ends = {}};
            core::clear(&message);
            held = differential::hosted_alike(context->allocator, &built.ir, &built.registry, static_cast<uint32_t>(built.ir.entry), limits, &hosted, &message, &trap,
                                              {.data = built.plain.data, .count = built.plain_count}) == differential::compared_t::alike &&
                   (trap == bytecode::trap_t::none || trap == bytecode::trap_t::host_trap || trap == bytecode::trap_t::host_breach || trap == bytecode::trap_t::out_of_memory) && (run % 2 == 1 || trap == bytecode::trap_t::none);
            ended[trap == bytecode::trap_t::none ? 0 : trap == bytecode::trap_t::host_trap ? 1 : trap == bytecode::trap_t::host_breach ? 2 : 3]++;
            if (!held)
            {
                printf("a host's calls, level %u, run %u, host seed %llu, ended by trap %u: %.*s\n%.*s\n", level, run, static_cast<unsigned long long>(host.seed), static_cast<uint32_t>(trap), static_cast<int>(message.bytes.count), message.bytes.data,
                       static_cast<int>(dump.bytes.count), dump.bytes.data);
            }
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&dump.bytes);
        core::destroy(&message.bytes);
        destroy(&built);
    }
    printf("pyco-script-codegen-tests: a host's calls from the IR: %u returned, %u trapped, %u broke a promise, %u ran out of memory\n", ended[0], ended[1], ended[2], ended[3]);
    PYCO_SCRIPT_CHECK(context, ended[0] > 300 && ended[1] > 0 && ended[2] > 0 && ended[3] > 0);
}

void entries_inside_a_hosts_calls_run_there_alike(test::context_t *context)
{
    // The same program, its host's functions free to call script (plans/007-boundary 03-1): every second call starts an
    // entry of the program's own, drawn with its numbers and its budget, whose calls start others. It runs on the VM
    // whichever engine calls it, at that engine's level and in its steps, and how it ended goes into what the host
    // answers; so each engine that hands over another level or takes back another count of steps parts from the rest.
    test::random_t random = {.state = test::seed(context)};
    uint32_t ended[5] = {}; // returned, a trap of the host's, a breach, past the steps, past the depth
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        build_text(context->allocator, HOSTED_TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && _hosted(&built, true) && (level == 0 || optimize_program(&built)));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = true;
        for (uint32_t run = 0; run < 300 && held; run++)
        {
            const interpreter::limits_t limits = {.recursion_limit = run % 3 == 0 ? 6u : 64u, .step_budget = run % 5 == 0 ? 60u : 4000u};
            differential::drawn_host_t host = {.seed = test::next(&random), .wrong_values = 0, .broken_calls = run % 2 == 0 ? 0u : 4u};
            bytecode::trap_t trap = bytecode::trap_t::none;
            differential::compared_host_t hosted = {.give = _give, .begin = nullptr, .alike = nullptr, .keep = nullptr, .as_kept = nullptr, .user = &host, .ends = {}};
            core::clear(&message);
            held = differential::hosted_alike(context->allocator, &built.ir, &built.registry, static_cast<uint32_t>(built.ir.entry), limits, &hosted, &message, &trap,
                                              {.data = built.plain.data, .count = built.plain_count}) == differential::compared_t::alike;
            ended[trap == bytecode::trap_t::none ? 0 : trap == bytecode::trap_t::host_trap ? 1 : trap == bytecode::trap_t::budget_exhausted ? 3 : trap == bytecode::trap_t::stack_overflow ? 4 : 2]++;
            if (!held)
            {
                printf("entries inside a host's calls, level %u, run %u, host seed %llu, ended by trap %u: %.*s\n", level, run, static_cast<unsigned long long>(host.seed), static_cast<uint32_t>(trap), static_cast<int>(message.bytes.count), message.bytes.data);
            }
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
    printf("pyco-script-codegen-tests: entries inside a host's calls: %u returned, %u trapped, %u broke a promise or ran out of memory, %u ran out of steps, %u nested too deep\n", ended[0], ended[1], ended[2], ended[3], ended[4]);
    PYCO_SCRIPT_CHECK(context, ended[0] > 0 && ended[1] > 0 && ended[2] > 0 && ended[3] > 0);
}
