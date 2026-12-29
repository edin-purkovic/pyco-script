// examples/wanderers/wanderers.cpp - a small world whose creatures are scripted, from the first line of a host to its
// last. Read it from the top down:
//
//   1. the world, plain C++: 200 wanderers on a plain
//   2. what the world offers its scripts: functions, a handle with properties, an event, two annotations
//   3. compiling a script, and printing what the compiler says of one that is wrong
//   4. reading what a script declares: the fields of its state, as an editor would list them
//   5. a turn: one function of the script's over every wanderer, in one batch, with a budget and a trap handled
//   6. the bell: the host tells its scripts something, by an annotation
//   7. a new version of the script: compiled beside the old one, and every state taken across
//
//     wanderers <the folder of wanderer.pyco and wanderer_2.pyco>
//
// It prints what examples/wanderers/expected.txt holds, the same on every machine.

#include <pyco-script/pyco_script.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

// ---- 1. the world ---------------------------------------------------------------------------------------------------

static constexpr uint32_t WANDERERS = 200;

// What a script holds of a wanderer: a handle, 64 bits that it can pass on and compare and never look into. They are
// numbered from 1, since 0 is the handle that a script's own field begins with, and stands for nobody.
struct wanderer_t
{
    uint64_t number;
};

struct world_t
{
    // The host's own arrays. The script reads and writes `at` where it stands.
    vector2_t at[WANDERERS];
    vector2_t home[WANDERERS];
    int32_t energy[WANDERERS];
    wanderer_t who[WANDERERS];
    uint32_t arrivals;
    host_trap_t nobody; // what a script's use of a handle to nobody stops with
};

static void begin(world_t *world)
{
    for (uint32_t index = 0; index < WANDERERS; index++)
    {
        world->home[index] = {(float)(index % 20) * 5.0f, (float)(index / 20) * 10.0f};
        world->at[index] = world->home[index];
        world->energy[index] = 100;
        world->who[index] = {index + 1};
    }
    world->arrivals = 0;
}

// ---- 2. what the world offers its scripts ---------------------------------------------------------------------------

// Functions of C++, by C++'s types. One that needs the host's own things takes the call first: `user_data` is what the
// context was made with, so nothing here is global.

static world_t *world_of(host_call_t *call)
{
    return (world_t *)user_data(call);
}

// `plain.camp(number)`: the camps stand on a ring, and start again after the last.
static vector2_t camp(int32_t number)
{
    static const vector2_t CAMPS[] = {{20.0f, 20.0f}, {80.0f, 20.0f}, {80.0f, 80.0f}, {20.0f, 80.0f}};
    return CAMPS[(uint32_t)number % 4];
}

// Whether a handle is one of the world's; a script's entry that used another stops once the function has returned, with
// a trap of the host's own.
static bool is_somebody(host_call_t *call, wanderer_t who)
{
    if (who.number >= 1 && who.number <= WANDERERS)
    {
        return true;
    }
    raise(call, world_of(call)->nobody);
    return false;
}

// `who.home`, which a script reads, and `who.energy`, which it writes too.
static vector2_t home_of(host_call_t *call, wanderer_t who)
{
    return is_somebody(call, who) ? world_of(call)->home[who.number - 1] : vector2_t{};
}

static int32_t energy_of(host_call_t *call, wanderer_t who)
{
    return is_somebody(call, who) ? world_of(call)->energy[who.number - 1] : 0;
}

static void set_energy(host_call_t *call, wanderer_t who, int32_t energy)
{
    if (is_somebody(call, who))
    {
        world_of(call)->energy[who.number - 1] = energy;
    }
}

// `emit plain.arrived(who, number)`: a script tells the host what happened. The host writes it down and acts on it
// later.
static void arrived(host_call_t *call, wanderer_t, int32_t)
{
    world_of(call)->arrivals++;
}

// `@range(0.1, 5.0)`: the struct one use of it fills in.
struct range_t
{
    float32_t low;
    float32_t high;
};

// The two functions the host will call, as a script writes their signatures: `find` finds them by these, and the
// compiler holds a script to them, so a script that lacks one is told so by a diagnostic of its own.
static constexpr entry_row_t UPDATE = {.name = "mind.update", .signature = "function(&mutable this mind, &mutable at vec2, who plain.wanderer)"};
static constexpr entry_row_t ON_BELL = {.name = nullptr, .signature = "function(&mutable this mind)"};

static host_t *offered(world_t *world)
{
    host_t *host = create_host();
    module_t plain = add_module(host, "plain");
    add_handle<wanderer_t>(plain, "wanderer");
    world->nobody = add_trap(plain, "nobody");
    const property_options_t may_raise = {.traps = {.first = &world->nobody, .count = 1, .stride = 0}};
    add_property(plain, "home", home_of, may_raise);
    add_property(plain, "energy", energy_of, set_energy, may_raise);
    add_function(plain, "camp", camp, {.effect = effect_t::pure, .traps = {}});
    add_event(plain, "arrived", arrived);
    add_annotation<range_t>(host, "range", {field("low", &range_t::low), field("high", &range_t::high)}, {.targets = ON_FIELD, .repeatable = false});
    add_annotation(host, "on_bell", {.targets = ON_METHOD, .repeatable = false});
    expect_entry(host, &UPDATE);
    expect_annotated(host, "on_bell", &ON_BELL);
    // Each `add_*` answers whether it was taken, and none has to be asked: what was wrong is told here, all of it.
    if (!is_valid(host))
    {
        text_t errors = host_errors(host);
        fprintf(stderr, "%.*s\n", (int)errors.length, errors.data);
        destroy(host);
        return nullptr;
    }
    return host;
}

// ---- 3. compiling ---------------------------------------------------------------------------------------------------

// The program of one file, or null, with what the compiler says of it on standard error.
static program_t *compiled(host_t *host, const char *folder, const char *name)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", folder, name);
    static char text[1 << 16];
    FILE *file = fopen(path, "rb");
    if (file == nullptr)
    {
        fprintf(stderr, "%s can't be read\n", path);
        return nullptr;
    }
    uint32_t length = (uint32_t)fread(text, 1, sizeof(text), file);
    bool whole = feof(file) != 0;
    fclose(file);
    if (!whole)
    {
        fprintf(stderr, "%s is longer than the %zu bytes this example reads\n", path, sizeof(text));
        return nullptr;
    }

    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    compile_options_t options = {};
    options.root = {name, (uint32_t)strlen(name)};
    options.host = host;
    if (compile_text(compiler, {text, length}, options, &program) != compiled_t::compiled)
    {
        text_t report = diagnostics_text(compiler);
        fprintf(stderr, "%.*s", (int)report.length, report.data);
    }
    destroy(compiler); // the program lives on without it
    return program;
}

// ---- 4. what a script declares --------------------------------------------------------------------------------------

// A number, a bool, a string or an array at `at`, by its type: what an editor's row would show.
static void print_value(const program_t *program, host_type_t type, const void *at)
{
    const type_info_t info = type_info(program, type);
    if (info.kind == type_kind_t::scalar && info.scalar == value_type_t::float32)
    {
        printf("%.1f", *(const float32_t *)at);
    }
    else if (info.kind == type_kind_t::scalar && info.scalar == value_type_t::int32)
    {
        printf("%d", *(const int32_t *)at);
    }
    else if (info.kind == type_kind_t::scalar && info.scalar == value_type_t::boolean)
    {
        printf("%s", *(const bool *)at ? "true" : "false");
    }
    else if (info.kind == type_kind_t::string)
    {
        text_t text = text_of(*(const string_t *)at);
        printf("\"%.*s\"", (int)text.length, text.data);
    }
    else if (info.kind == type_kind_t::array)
    {
        uint32_t count = 0;
        elements_of(at, &count);
        printf("%u of them", count);
    }
}

// The fields of a script's struct: what its author wrote of each, what a new one holds, and the range that an `@range`
// gives it.
static void print_fields(const program_t *program, host_type_t type, const void *made)
{
    const declaration_t declared = declaration_of(program, type);
    for (uint32_t index = 0; index < declared.member_count; index++)
    {
        const member_t field = member_at(program, declared, index);
        printf("  %.*s %.*s = ", (int)field.name.length, field.name.data, (int)field.written.length, field.written.data);
        print_value(program, field.type, (const char *)made + field.offset);
        const range_t *range = find_annotation<range_t>(program, field, "range");
        if (range != nullptr)
        {
            printf(", from %.1f to %.1f", range->low, range->high);
        }
        printf("   %.*s\n", (int)field.documentation.length, field.documentation.data);
    }
}

// ---- 5. a script and its states, and a turn -------------------------------------------------------------------------

// A compiled script, and a state of its own for each wanderer. The host knows nothing of what a state holds: it asks
// the program how large one is, keeps that many bytes, and lends them to the script.
struct script_t
{
    program_t *program;
    host_type_t mind;
    layout_t layout;
    function_t update;
    char *minds; // `layout.size` bytes for each wanderer
};

static bool loaded(host_t *host, const char *folder, const char *name, script_t *script)
{
    *script = {};
    script->program = compiled(host, folder, name);
    if (script->program == nullptr)
    {
        return false;
    }
    reason_t why; // of the last question asked, so it is looked at after each
    const shared_type_t mind = {.text = "mind"};
    script->mind = type_of(script->program, &mind, &why);
    if (why.length != 0)
    {
        fprintf(stderr, "%s: %s\n", name, why.text);
        return false;
    }
    script->update = find(script->program, &UPDATE, &why); // found once, and called every turn
    if (why.length != 0)
    {
        fprintf(stderr, "%s: %s\n", name, why.text);
        return false;
    }
    script->layout = layout_of(script->program, script->mind);
    script->minds = (char *)calloc(WANDERERS, script->layout.size);
    return script->minds != nullptr;
}

// One turn: `update` over all of them in one entry, each its own state, its own place and its own handle.
static void turn(context_t *context, world_t *world, script_t *script, uint32_t number)
{
    const uint32_t size = script->layout.size;
    // A script that loops without end is stopped, and the world goes on. The steps are the whole batch's, some 500 for
    // each wanderer.
    const call_options_t options = {.step_budget = 100'000};
    uint32_t first = 0;
    while (first < WANDERERS)
    {
        // An address of the first, its size, and how far it is to the next. A state is `owned`: it holds strings and
        // arrays of its own, which the script may grow where they stand.
        const batch_value_t values[] = {
            {.value = {.address = script->minds + (size_t)first * size, .size = size, .kind = argument_kind_t::owned}, .stride = size},
            {.value = {.address = world->at + first, .size = sizeof(vector2_t)}, .stride = sizeof(vector2_t)},
            {.value = {.address = world->who + first, .size = sizeof(wanderer_t)}, .stride = sizeof(wanderer_t)},
        };
        const call_status_t status = run_batch(context, script->update, WANDERERS - first, values, 3, options);
        if (status == call_status_t::returned)
        {
            return;
        }
        // A trap ends the batch at the element that made it: those before it are done, and the host may go on after it.
        const uint32_t failed = first + elements_done(context);
        const text_t report = status == call_status_t::trapped ? render_trap(context) : trap_message(context);
        printf("turn %u, wanderer %u: %.*s", number, failed, (int)report.length, report.data);
        world->energy[failed] = 100;
        first = failed + 1;
    }
}

// ---- 6. the bell ----------------------------------------------------------------------------------------------------

// What a script tells its host is an event. What a host tells its scripts is a call: here, of every method that carries
// `@on_bell`, whatever its name is, for every wanderer.
static void ring(context_t *context, script_t *script, uint32_t number)
{
    const uint32_t size = script->layout.size;
    for (uint32_t index = 0; index < declaration_count(script->program); index++)
    {
        const declaration_t declared = declaration_at(script->program, index);
        if (!has_annotation(script->program, declared, "on_bell"))
        {
            continue;
        }
        const function_t heard = find(script->program, declared, &ON_BELL);
        const batch_value_t mind = {.value = {.address = script->minds, .size = size, .kind = argument_kind_t::owned}, .stride = size};
        const bool rung = run_batch(context, heard, WANDERERS, &mind, 1) == call_status_t::returned;
        printf("turn %u, the bell: %.*s, %s\n", number, (int)declared.name.length, declared.name.data, rung ? "all of them" : "stopped");
    }
}

// ---- 7. a new version of the script ---------------------------------------------------------------------------------

// Every state made anew as the new script's, from the old one's: a field goes to the one of its name and its type. What
// has no place in the new one is told, and the rest is the new script's own default.
static bool taken_across(context_t *context, const script_t *old, script_t *script)
{
    reason_t why = {};
    for (uint32_t index = 0; index < WANDERERS; index++)
    {
        const char *from = old->minds + (size_t)index * old->layout.size;
        char *to = script->minds + (size_t)index * script->layout.size;
        if (!copy_across(context, script->program, script->mind, to, script->layout.size, old->program, old->mind, from, old->layout.size, &why))
        {
            fprintf(stderr, "wanderer %u: %s\n", index, why.text);
            return false;
        }
        if (index == 0)
        {
            printf("taken across, but for: %s\n", why.text);
        }
    }
    return true;
}

// The states' strings and arrays go back first, then their memory, then the program they are of.
static void unload(context_t *context, script_t *script)
{
    for (uint32_t index = 0; index < WANDERERS && script->minds != nullptr; index++)
    {
        destroy(context, script->program, script->mind, script->minds + (size_t)index * script->layout.size, script->layout.size);
    }
    free(script->minds);
    destroy(script->program);
    *script = {};
}

// ---- all of it ------------------------------------------------------------------------------------------------------

static void print_world(const world_t *world, uint32_t number)
{
    printf("turn %u: %u arrivals, wanderer 0 at (%.2f, %.2f), wanderer 199 at (%.2f, %.2f)\n", number, world->arrivals, world->at[0].x, world->at[0].y, world->at[199].x, world->at[199].y);
}

// It ends by `return 1` wherever something is wrong and gives nothing back there: the program is over, and the system
// takes it all. A host that goes on after a script it couldn't load gives back what it has, as `unload` does.
int main(int argument_count, char **arguments)
{
    const char *folder = argument_count > 1 ? arguments[1] : ".";
    static world_t world;
    begin(&world);
    host_t *host = offered(&world);
    if (host == nullptr)
    {
        return 1;
    }
    // One context for this thread, for every script it runs.
    context_t *context = create_context({.user_data = &world});
    script_t script;
    script_t next;
    if (!loaded(host, folder, "wanderer.pyco", &script))
    {
        return 1;
    }
    for (uint32_t index = 0; index < WANDERERS; index++)
    {
        reason_t why = {};
        if (!initialize(script.program, script.mind, script.minds + (size_t)index * script.layout.size, script.layout.size, &why))
        {
            fprintf(stderr, "%s\n", why.text);
            return 1;
        }
    }
    printf("wanderer.pyco: a mind is %u bytes\n", script.layout.size);
    print_fields(script.program, script.mind, script.minds);

    for (uint32_t number = 1; number <= 100; number++)
    {
        if (number == 80)
        {
            world.energy[7] = 0; // a mistake of the host's, which the script didn't think of either
        }
        turn(context, &world, &script, number);
        if (number == 50)
        {
            ring(context, &script, number);
        }
        if (number % 25 == 0)
        {
            print_world(&world, number);
        }
    }

    // The script is edited while the world runs: here, by reading another file.
    if (!loaded(host, folder, "wanderer_2.pyco", &next) || !taken_across(context, &script, &next))
    {
        return 1;
    }
    unload(context, &script);
    printf("wanderer_2.pyco: a mind is %u bytes\n", next.layout.size);
    for (uint32_t number = 101; number <= 200; number++)
    {
        turn(context, &world, &next, number);
        if (number % 50 == 0)
        {
            print_world(&world, number);
        }
    }
    printf("wanderer 0 now:\n");
    print_fields(next.program, next.mind, next.minds);

    unload(context, &next);
    destroy(context);
    destroy(host);
    return 0;
}
