// tests/c/host.c - a host written in C99 alone, over pyco-script/pyco_script_c.h (plans/007-boundary 08): it offers a
// module with one of everything, compiles a program of two files, calls it in every way there is, keeps a state and
// takes it into a program compiled anew, reads what the program declares, and is told of its own mistakes. It asks for
// every function of the header, which ctest's pyco-script-c-names holds, and each answer it checks was worked out by
// hand from docs/language. It prints what is wrong and ends 1, or a line that says how much was held.

#include <pyco-script/pyco_script_c.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- the checks -----------------------------------------------------------------------------------------------------

static unsigned checks;
static unsigned wrong;

static void check(bool held, const char *what, int line)
{
    checks++;
    if (!held)
    {
        wrong++;
        printf("host.c:%d: %s\n", line, what);
    }
}

#define CHECK(held) check((held), #held, __LINE__)

static pyco_script_text_t text_from(const char *bytes)
{
    const pyco_script_text_t text = {.data = bytes, .length = (uint32_t)strlen(bytes)};
    return text;
}

static bool same(pyco_script_text_t text, const char *expected)
{
    const bool held = text.length == strlen(expected) && (text.length == 0 || memcmp(text.data, expected, text.length) == 0);
    if (!held)
    {
        printf("`%.*s` where it is `%s`\n", (int)text.length, text.data != NULL ? text.data : "", expected);
    }
    return held;
}

static bool says(const pyco_script_reason_t *why, const char *expected)
{
    const pyco_script_text_t text = {.data = why->text, .length = why->length};
    return same(text, expected) && why->text[why->length] == 0;
}

// ---- memory of the host's own ---------------------------------------------------------------------------------------

typedef struct memory_t
{
    size_t live; // bytes given and not back
    size_t given;
} memory_t;

static void *memory_allocate(void *user_data, size_t size, size_t alignment)
{
    memory_t *memory = (memory_t *)user_data;
    // The start of what malloc gave stands right before the block, so the block is at a pointer's alignment at least.
    const size_t step = alignment < sizeof(void *) ? sizeof(void *) : alignment;
    char *whole = (char *)malloc(size + step + sizeof(void *));
    char *block;
    if (whole == NULL)
    {
        return NULL;
    }
    block = whole + sizeof(void *);
    block += step - (size_t)((uintptr_t)block % step);
    memcpy(block - sizeof(void *), &whole, sizeof(whole));
    memory->live += size;
    memory->given += size;
    return block;
}

static void memory_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    memory_t *memory = (memory_t *)user_data;
    char *whole;
    (void)alignment;
    memcpy(&whole, (char *)pointer - sizeof(void *), sizeof(whole));
    memory->live -= size;
    free(whole);
}

// ---- what the host offers -------------------------------------------------------------------------------------------

typedef struct spot_t
{
    float x;
    float y;
    int32_t level;
} spot_t;

enum
{
    LEVEL_LOW = 1,
    LEVEL_HIGH = 4
};

typedef struct near_t // `@near(low, high)`
{
    int32_t low;
    int32_t high;
} near_t;

// A `span[scene.spot]`, a `?scene.spot` and an `int or scene.level`, as the header's table has them.
typedef struct spots_t
{
    spot_t *first;
    uint32_t count;
    uint32_t stride;
} spots_t;

typedef struct maybe_spot_t
{
    spot_t held;
    bool present;
} maybe_spot_t;

typedef struct found_t
{
    uint32_t tag;
    union
    {
        int32_t held;
        int32_t failed;
    } as;
} found_t;

typedef struct world_t
{
    int32_t speed[4]; // each node's, by its handle
    uint64_t left;    // the last that `scene.left` named
    int32_t left_count;
    pyco_script_host_trap_t no_parent;
    pyco_script_host_type_t ints;   // `[]int`
    pyco_script_host_type_t counts; // `[string: int]`
    uint32_t called_line;
} world_t;

static world_t *world_of(pyco_script_host_call_t *call)
{
    return (world_t *)pyco_script_user_data(call);
}

static pyco_script_value_t of_int32(int32_t number)
{
    const pyco_script_value_t value = {.type = PYCO_SCRIPT_VALUE_TYPE_INT32, .as = {.int32 = number}};
    return value;
}

static void square(pyco_script_host_call_t *call, void *function_data)
{
    const int32_t number = pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_INT32).int32;
    pyco_script_give(call, 0, of_int32(number * number + *(const int32_t *)function_data));
}

static void moved(pyco_script_host_call_t *call, void *function_data)
{
    const spot_t *from = (const spot_t *)pyco_script_argument_bytes(call, 0, sizeof(spot_t));
    const pyco_script_vector2_t *step = (const pyco_script_vector2_t *)pyco_script_argument_bytes(call, 1, sizeof(pyco_script_vector2_t));
    spot_t to;
    (void)function_data;
    to = *from;
    to.x += step->x;
    to.y += step->y;
    pyco_script_give_bytes(call, 0, &to, sizeof(to));
}

// `greeting(name string) string`: by its text.
static void greeting(pyco_script_host_call_t *call, void *function_data)
{
    const pyco_script_string_t *name = (const pyco_script_string_t *)pyco_script_argument_bytes(call, 0, sizeof(pyco_script_string_t));
    const pyco_script_text_t text = pyco_script_text_of(*name);
    char made[64];
    (void)function_data;
    snprintf(made, sizeof(made), "hello, %.*s", (int)text.length, text.data);
    pyco_script_give_text(call, 0, text_from(made));
}

// `named(number int) string`: by a string made for the call.
static void named(pyco_script_host_call_t *call, void *function_data)
{
    pyco_script_string_t made = {0};
    char digits[16];
    (void)function_data;
    snprintf(digits, sizeof(digits), "n%d", (int)pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_INT32).int32);
    if (pyco_script_call_make_text(call, text_from(digits), &made))
    {
        pyco_script_give_bytes(call, 0, &made, sizeof(made));
        return;
    }
    pyco_script_raise_out_of_memory(call);
}

// `doubled(values []int) []int`
static void doubled(pyco_script_host_call_t *call, void *function_data)
{
    uint32_t count = 0;
    const int32_t *values = (const int32_t *)pyco_script_elements_of(pyco_script_argument_bytes(call, 0, sizeof(void *)), &count);
    int32_t made[8];
    void *array = NULL;
    uint32_t index;
    (void)function_data;
    for (index = 0; index < count && index < 8; index++)
    {
        made[index] = 2 * values[index];
    }
    if (pyco_script_call_make_array(call, world_of(call)->ints, made, index, sizeof(int32_t), &array))
    {
        pyco_script_give_bytes(call, 0, &array, sizeof(array));
    }
}

// `placed(words []string) [string: int]`: each word to its last place.
static void placed(pyco_script_host_call_t *call, void *function_data)
{
    uint32_t count = 0;
    const pyco_script_string_t *words = (const pyco_script_string_t *)pyco_script_elements_of(pyco_script_argument_bytes(call, 0, sizeof(void *)), &count);
    void *map = NULL;
    int32_t index;
    (void)function_data;
    for (index = 0; index < (int32_t)count; index++)
    {
        if (!pyco_script_call_insert_entry(call, world_of(call)->counts, words + index, sizeof(words[0]), &index, sizeof(index), &map))
        {
            pyco_script_raise_out_of_memory(call);
            return;
        }
    }
    pyco_script_give_bytes(call, 0, &map, sizeof(map));
}

// `applied(with function(int) int, number int) int`: a function of the script's, called from inside.
static void applied(pyco_script_host_call_t *call, void *function_data)
{
    const pyco_script_function_t with = pyco_script_argument_function(call, 0);
    int32_t number = 0;
    int32_t gave = 0;
    const pyco_script_argument_t values[] = {{.address = &number, .size = sizeof(number)}, {.address = &gave, .size = sizeof(gave)}};
    (void)function_data;
    CHECK(pyco_script_copy_argument(call, 1, &number, sizeof(number)));
    CHECK(pyco_script_call(pyco_script_context_of(call), with, values, 2, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED);
    pyco_script_give_bytes(call, 0, &gave, sizeof(gave)); // a number by its bytes, as a language without unions gives it
}

// `bump(&mutable number int)`
static void bump(pyco_script_host_call_t *call, void *function_data)
{
    (void)function_data;
    pyco_script_write(call, 0, of_int32(pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_INT32).int32 + 1));
}

// `lift(&mutable at scene.spot)`, where it stands.
static void lift(pyco_script_host_call_t *call, void *function_data)
{
    spot_t *at = (spot_t *)pyco_script_lent_bytes(call, 0, sizeof(spot_t));
    (void)function_data;
    at->y += 10.0f;
    at->level = LEVEL_HIGH;
}

// `negate(&mutable values []int)`, its elements where they stand.
static void negate(pyco_script_host_call_t *call, void *function_data)
{
    uint32_t count = 0;
    int32_t *values = (int32_t *)pyco_script_lent_elements(call, 0, sizeof(int32_t), &count);
    uint32_t index;
    (void)function_data;
    for (index = 0; index < count; index++)
    {
        values[index] = -values[index];
    }
}

// `rename(&mutable name string)`: held, written over, and given back.
static void rename_it(pyco_script_host_call_t *call, void *function_data)
{
    pyco_script_string_t name = {0};
    (void)function_data;
    CHECK(pyco_script_hold_argument(call, 0, &name, sizeof(name)));
    CHECK(pyco_script_assign_text(pyco_script_context_of(call), &name, text_from("renamed"), NULL));
    pyco_script_write_bytes(call, 0, &name, sizeof(name));
}

// `settle(&mutable spots span[scene.spot])`: the last put at the first's place.
static void settle(pyco_script_host_call_t *call, void *function_data)
{
    const spots_t *spots = (const spots_t *)pyco_script_argument_bytes(call, 0, sizeof(spots_t));
    (void)function_data;
    CHECK(spots->count == 2 && spots->stride == sizeof(spot_t));
    pyco_script_write_element(call, 0, spots->count - 1, spots->first, sizeof(spot_t));
}

// `nearest(to scene.spot) ?scene.spot` and `level_of(name string) int or scene.level`
static void nearest(pyco_script_host_call_t *call, void *function_data)
{
    maybe_spot_t made = {.present = false};
    (void)function_data;
    made.held = *(const spot_t *)pyco_script_argument_bytes(call, 0, sizeof(spot_t));
    made.present = made.held.x > 0.0f;
    pyco_script_give_bytes(call, 0, &made, sizeof(made));
}

static void level_of(pyco_script_host_call_t *call, void *function_data)
{
    const pyco_script_text_t name = pyco_script_text_of(*(const pyco_script_string_t *)pyco_script_argument_bytes(call, 0, sizeof(pyco_script_string_t)));
    found_t made;
    (void)function_data;
    made.tag = name.length == 3 ? 0 : 1;
    made.as.held = name.length == 3 ? 30 : LEVEL_HIGH;
    pyco_script_give_bytes(call, 0, &made, sizeof(made));
}

// `parent(of scene.node) scene.node`: none has one but the first three.
static void parent(pyco_script_host_call_t *call, void *function_data)
{
    const uint64_t of = pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_UINT64).uint64;
    const pyco_script_value_t gives = {.type = PYCO_SCRIPT_VALUE_TYPE_UINT64, .as = {.uint64 = of + 1}};
    pyco_script_position_t position;
    (void)function_data;
    pyco_script_called_from(call, &position);
    world_of(call)->called_line = position.line;
    if (of >= 3)
    {
        pyco_script_raise(call, world_of(call)->no_parent);
    }
    pyco_script_give(call, 0, gives);
}

static void hungry(pyco_script_host_call_t *call, void *function_data)
{
    (void)function_data;
    pyco_script_raise_out_of_memory(call);
}

// `careless(number int64) int64`: a mistake of the host's, a value read as another type than its own.
static void careless(pyco_script_host_call_t *call, void *function_data)
{
    int32_t half = 5;
    const int64_t gives = 1;
    (void)function_data;
    CHECK(!pyco_script_copy_argument(call, 0, &half, sizeof(half)) && half == 5);
    pyco_script_give_bytes(call, 0, &gives, sizeof(gives));
}

// `node.speed`
static void get_speed(pyco_script_host_call_t *call, void *function_data)
{
    (void)function_data;
    pyco_script_give(call, 0, of_int32(world_of(call)->speed[pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_UINT64).uint64 % 4]));
}

static void set_speed(pyco_script_host_call_t *call, void *function_data)
{
    (void)function_data;
    world_of(call)->speed[pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_UINT64).uint64 % 4] = pyco_script_argument(call, 1, PYCO_SCRIPT_VALUE_TYPE_INT32).int32;
}

// `node.faster(more int) int`
static void faster(pyco_script_host_call_t *call, void *function_data)
{
    const uint64_t node = pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_UINT64).uint64 % 4;
    (void)function_data;
    world_of(call)->speed[node] += pyco_script_argument(call, 1, PYCO_SCRIPT_VALUE_TYPE_INT32).int32;
    pyco_script_give(call, 0, of_int32(world_of(call)->speed[node]));
}

static void left(pyco_script_host_call_t *call, void *function_data)
{
    (void)function_data;
    world_of(call)->left = pyco_script_argument(call, 0, PYCO_SCRIPT_VALUE_TYPE_UINT64).uint64;
    world_of(call)->left_count += pyco_script_argument(call, 1, PYCO_SCRIPT_VALUE_TYPE_INT32).int32;
}

typedef void called_t(pyco_script_host_call_t *call, void *function_data);

static bool add_function(pyco_script_module_t module, const char *name, const char *signature, called_t *called, pyco_script_effect_t effect)
{
    const pyco_script_function_row_t row = {.name = name, .signature = signature, .called = called, .effect = effect};
    return pyco_script_add_function(module, &row);
}

static const pyco_script_entry_row_t UPDATE = {.name = "mover.update", .signature = "function(&mutable this mover, dt float) int"};
static const pyco_script_entry_row_t ON_HIT = {.signature = "function(damage int) int"};

// The types, the constants and the trap.
static void add_types(pyco_script_module_t scene, world_t *world)
{
    static const int32_t LIMIT = 12;
    static const char NODE = 0; // whose address is the handle's identity
    const pyco_script_case_row_t levels[] = {{"low", LEVEL_LOW}, {"high", LEVEL_HIGH}};
    const pyco_script_enum_row_t level = {.name = "level", .integer = PYCO_SCRIPT_VALUE_TYPE_INT32, .cases = levels, .case_count = 2, .spelling = "enum level"};
    const pyco_script_field_row_t fields[] = {
        {.name = "x", .type = {.text = "float"}, .offset = offsetof(spot_t, x), .size = sizeof(float)},
        {.name = "y", .type = {.text = "float"}, .offset = offsetof(spot_t, y), .size = sizeof(float)},
        {.name = "level", .type = {.text = "scene.level"}, .offset = offsetof(spot_t, level), .size = sizeof(int32_t)},
    };
    const pyco_script_type_row_t spot = {.name = "spot", .size = sizeof(spot_t), .alignment = sizeof(float), .fields = fields, .field_count = 3, .spelling = "spot_t"};
    const pyco_script_handle_row_t node = {.name = "node", .identity = &NODE};
    const pyco_script_constant_row_t limit = {.name = "LIMIT", .type = {.text = "int"}, .value = &LIMIT, .size = sizeof(LIMIT)};
    const pyco_script_constant_row_t title = {.name = "TITLE", .type = {.text = "string"}, .value = "the scene", .size = 9};
    CHECK(pyco_script_add_enum(scene, &level) && pyco_script_add_type(scene, &spot) && pyco_script_add_handle(scene, &node));
    CHECK(pyco_script_add_constant(scene, &limit) && pyco_script_add_constant(scene, &title));
    world->no_parent = pyco_script_add_trap(scene, "no_parent");
    CHECK(world->no_parent._name != 0);
}

// The functions by their signatures as text; and those that a text can't say, by rows.
static void add_functions(pyco_script_module_t scene, const world_t *world)
{
    static int32_t one = 1;
    CHECK(add_function(scene, "moved", "function(from scene.spot, step vec2) scene.spot", moved, PYCO_SCRIPT_EFFECT_PURE));
    CHECK(add_function(scene, "greeting", "function(name string) string", greeting, PYCO_SCRIPT_EFFECT_PURE));
    CHECK(add_function(scene, "named", "function(number int) string", named, PYCO_SCRIPT_EFFECT_PURE));
    CHECK(add_function(scene, "doubled", "function(values []int) []int", doubled, PYCO_SCRIPT_EFFECT_READS));
    CHECK(add_function(scene, "placed", "function(words []string) [string: int]", placed, PYCO_SCRIPT_EFFECT_READS));
    CHECK(add_function(scene, "applied", "function(with function(int) int, number int) int", applied, PYCO_SCRIPT_EFFECT_MAY_CALL_SCRIPT));
    CHECK(add_function(scene, "bump", "function(&mutable number int)", bump, PYCO_SCRIPT_EFFECT_WRITES));
    CHECK(add_function(scene, "negate", "function(&mutable values []int)", negate, PYCO_SCRIPT_EFFECT_WRITES));
    CHECK(add_function(scene, "rename", "function(&mutable name string)", rename_it, PYCO_SCRIPT_EFFECT_WRITES));
    CHECK(add_function(scene, "settle", "function(&mutable spots span[scene.spot])", settle, PYCO_SCRIPT_EFFECT_WRITES));
    CHECK(add_function(scene, "nearest", "function(to scene.spot) ?scene.spot", nearest, PYCO_SCRIPT_EFFECT_READS));
    CHECK(add_function(scene, "level_of", "function(name string) int or scene.level", level_of, PYCO_SCRIPT_EFFECT_READS));
    CHECK(add_function(scene, "hungry", "function()", hungry, PYCO_SCRIPT_EFFECT_WRITES));
    CHECK(add_function(scene, "careless", "function(number int64) int64", careless, PYCO_SCRIPT_EFFECT_WRITES));
    {
        // One by its parts, with data of its own; and one that writes what it is lent where it stands.
        const pyco_script_parameter_row_t number = {.name = "number", .type = {.text = "int"}};
        const pyco_script_shared_type_t result = {.text = "int"};
        const pyco_script_function_row_t squares = {.name = "square", .parameters = &number, .parameter_count = 1, .results = &result, .result_count = 1, .called = square, .function_data = &one, .effect = PYCO_SCRIPT_EFFECT_PURE};
        const pyco_script_parameter_row_t at = {.name = "at", .type = {.text = "scene.spot"}, .mode = PYCO_SCRIPT_PARAMETER_MODE_MUTABLE_REFERENCE, .in_place = true};
        const pyco_script_function_row_t lifts = {.name = "lift", .parameters = &at, .parameter_count = 1, .called = lift};
        CHECK(pyco_script_add_function(scene, &squares) && pyco_script_add_function(scene, &lifts));
    }
    {
        const pyco_script_function_row_t parents = {.name = "parent", .signature = "function(of scene.node) scene.node", .called = parent, .traps = &world->no_parent, .trap_count = 1};
        const pyco_script_function_row_t method = {.name = "faster", .signature = "function(node scene.node, more int) int", .called = faster};
        const pyco_script_property_row_t speed = {
            .name = "speed",
            .get = {.signature = "function(node scene.node) int", .called = get_speed, .effect = PYCO_SCRIPT_EFFECT_READS},
            .set = {.signature = "function(node scene.node, to int)", .called = set_speed},
        };
        const pyco_script_event_row_t leaves = {.name = "left", .signature = "function(node scene.node, count int)", .received = left};
        CHECK(pyco_script_add_function(scene, &parents) && pyco_script_add_method(scene, &method));
        CHECK(pyco_script_add_property(scene, &speed) && pyco_script_add_event(scene, &leaves));
    }
}

static pyco_script_host_t *offered(const pyco_script_allocator_t *allocator, world_t *world)
{
    static const int32_t NINE = 9;
    pyco_script_host_t *host = pyco_script_create_host(allocator);
    const pyco_script_module_t scene = pyco_script_add_module(host, "scene");
    const pyco_script_annotation_parameter_row_t parameters[] = {
        {.name = "low", .type = {.text = "int"}, .offset = offsetof(near_t, low), .size = sizeof(int32_t)},
        {.name = "high", .type = {.text = "int"}, .offset = offsetof(near_t, high), .size = sizeof(int32_t), .left_out = &NINE, .left_out_size = sizeof(NINE)},
    };
    const pyco_script_annotation_row_t near = {.name = "near", .size = sizeof(near_t), .alignment = sizeof(int32_t), .parameters = parameters, .parameter_count = 2, .targets = PYCO_SCRIPT_ON_FIELD | PYCO_SCRIPT_ON_CONSTANT};
    const pyco_script_annotation_row_t on_hit = {.name = "on_hit", .targets = PYCO_SCRIPT_ON_FUNCTION};
    const pyco_script_shared_type_t ints = {.text = "[]int"};
    CHECK(host != NULL && scene._host == host);
    add_types(scene, world);
    add_functions(scene, world);
    CHECK(pyco_script_add_annotation(host, &near) && pyco_script_add_annotation(host, &on_hit));
    CHECK(pyco_script_expect_entry(host, &UPDATE) && pyco_script_expect_annotated(host, "on_hit", &ON_HIT));
    world->ints = pyco_script_type_of_host(host, &ints);
    world->counts = pyco_script_type_spelled("[string: int]");
    CHECK(world->ints._name == pyco_script_type_spelled("[]int")._name && world->ints._name != 0);
    CHECK(pyco_script_is_valid(host) && same(pyco_script_host_errors(host), ""));
    return host;
}

// ---- the program ----------------------------------------------------------------------------------------------------

static const char MAIN[] =
    "import physics.queries\n"
    "import scene\n"
    "\n"
    "# What the host keeps of one mover.\n"
    "export mover :: struct {\n"
    "    # How far a second takes it.\n"
    "    @near(2) speed float = 1.5,\n"
    "    name string = \"nobody\",\n"
    "    seen []int,\n"
    "    at scene.spot,\n"
    "}\n"
    "\n"
    "export shape :: enum { empty, box(width int, height int) }\n"
    "\n"
    "@near(1, 5) export WAVE :: [3, 4]\n"
    "\n"
    "mover.update :: mutable function(dt float) int {\n"
    "    this.at.x += this.speed * dt\n"
    "    this.seen.push(this.seen.length() + 1)\n"
    "    return this.seen.length()\n"
    "}\n"
    "\n"
    "@on_hit hit :: function(damage int) int {\n"
    "    return damage * 2\n"
    "}\n"
    "\n"
    "export share :: function(count int) int {\n"
    "    return 100 / count\n"
    "}\n"
    "\n"
    "export shares :: function(count int) int {\n"
    "    return share(count) + 1\n"
    "}\n"
    "\n"
    "export step :: function(&mutable at float, speed float, &mutable sum float) float {\n"
    "    at += speed\n"
    "    sum += at\n"
    "    return at * 2.0\n"
    "}\n"
    "\n"
    "export total :: function(values []int, by_name [string: int], name string) int {\n"
    "    out := by_name[name] ?? -1\n"
    "    for value in values {\n"
    "        out += value\n"
    "    }\n"
    "    return out\n"
    "}\n"
    "\n"
    "export letters :: function(count int) (string, []int) {\n"
    "    out := \"\"\n"
    "    values := []int{}\n"
    "    for index in 0 ..< count {\n"
    "        out += \"ab\"\n"
    "        values.push(index)\n"
    "    }\n"
    "    return out, values\n"
    "}\n"
    "\n"
    "export counted :: function(count int) int {\n"
    "    out, values := letters(count)\n"
    "    return out.length() + values.length()\n"
    "}\n"
    "\n"
    "export careful :: function(health int) int {\n"
    "    assert(health > 0, \"health is {health}\")\n"
    "    return health\n"
    "}\n"
    "\n"
    "export endless :: function() int {\n"
    "    count := 0\n"
    "    while count >= 0 {\n"
    "        count = (count + 1) % 1000\n"
    "    }\n"
    "    return count\n"
    "}\n"
    "\n"
    "export deep :: function(count int) int {\n"
    "    return if count == 0 then 0 else deep(count - 1) + 1\n"
    "}\n"
    "\n"
    "export parents :: function(node scene.node) scene.node {\n"
    "    return scene.parent(scene.parent(node))\n"
    "}\n"
    "\n"
    "export starving :: function() {\n"
    "    scene.hungry()\n"
    "}\n"
    "\n"
    "export carelessly :: function() int64 {\n"
    "    return scene.careless(1)\n"
    "}\n"
    "\n"
    "# Everything of the host's, each answer held here.\n"
    "export everything :: function(node scene.node, by_two int) int {\n"
    "    assert(scene.square(5) == 26 && scene.LIMIT == 12 && scene.TITLE == \"the scene\")\n"
    "    spot := scene.moved(scene.spot { .x = 1.0, .y = 2.0 }, vec2(0.5, 0.25))\n"
    "    assert(spot == scene.spot { .x = 1.5, .y = 2.25, .level = scene.level.low })\n"
    "    assert(scene.greeting(\"you\") == \"hello, you\" && scene.named(7) == \"n7\")\n"
    "    assert(scene.doubled([1, 2, 3]) == [2, 4, 6] && scene.doubled([]int{}).length() == 0)\n"
    "    assert(scene.placed([\"a\", \"b\", \"a\"]) == [\"a\": 2, \"b\": 1])\n"
    "    assert(scene.applied(function(number int) int { return number * by_two }, 21) == 42)\n"
    "    number := 4\n"
    "    scene.bump(&mutable number)\n"
    "    assert(number == 5)\n"
    "    scene.lift(&mutable spot)\n"
    "    assert(spot.y == 12.25 && spot.level == scene.level.high)\n"
    "    values := [1, -2]\n"
    "    kept := values\n"
    "    scene.negate(&mutable values)\n"
    "    assert(values == [-1, 2] && kept == [1, -2])\n"
    "    name := \"old\"\n"
    "    scene.rename(&mutable name)\n"
    "    assert(name == \"renamed\")\n"
    "    spots := [spot, scene.spot{}]\n"
    "    scene.settle(&mutable spots)\n"
    "    assert(spots[1] == spot)\n"
    "    assert(scene.nearest(spot) == spot && scene.nearest(scene.spot{}) == none)\n"
    "    found := match scene.level_of(\"low\") {\n"
    "        .ok(level) => level\n"
    "        .failed(_) => -1\n"
    "    }\n"
    "    lost := match scene.level_of(\"nowhere\") {\n"
    "        .ok(_) => scene.level.low\n"
    "        .failed(level) => level\n"
    "    }\n"
    "    assert(found == 30 && lost == scene.level.high)\n"
    "    node.speed = 6\n"
    "    node.speed += 1\n"
    "    assert(node.faster(3) == 10 && node.speed == 10)\n"
    "    emit scene.left(node, 2)\n"
    "    emit scene.left(node, 3)\n"
    "    return queries.half(24)\n"
    "}\n";

static const char QUERIES[] = "export half :: function(of int) int {\n    return of / 2\n}\n";

// Its files, given by callbacks: the root's directory and one of `physics`.
typedef struct files_t
{
    unsigned listed;
    unsigned read;
} files_t;

static bool list_files(void *user_data, pyco_script_text_t directory, void *into, bool (*found)(void *list, pyco_script_text_t path))
{
    ((files_t *)user_data)->listed++;
    if (directory.length == 0)
    {
        return found(into, text_from("main.pyco"));
    }
    return directory.length != 7 || memcmp(directory.data, "physics", 7) != 0 || found(into, text_from("physics/queries.pyco"));
}

static bool read_file(void *user_data, pyco_script_text_t path, pyco_script_text_t *text)
{
    ((files_t *)user_data)->read++;
    *text = text_from(path.length == 9 ? MAIN : QUERIES);
    return path.length == 9 || path.length == 20;
}

static pyco_script_program_t *compiled(const pyco_script_allocator_t *allocator, pyco_script_host_t *host)
{
    files_t files = {0};
    const pyco_script_compiler_options_t own = {.allocator = allocator};
    const pyco_script_compile_options_t options = {.root = PYCO_SCRIPT_TEXT("main.pyco"), .files = {.user_data = &files, .list = list_files, .read = read_file}, .work_budgets = true, .host = host};
    pyco_script_compiler_t *compiler = pyco_script_create_compiler(&own);
    pyco_script_program_t *program = NULL;
    if (pyco_script_compile(compiler, &options, &program) != PYCO_SCRIPT_COMPILED_COMPILED)
    {
        const pyco_script_text_t said = pyco_script_diagnostics_text(compiler);
        printf("%.*s", (int)said.length, said.data);
    }
    CHECK(program != NULL && files.read == 2 && files.listed >= 2);
    CHECK(pyco_script_diagnostic_count(compiler) == 0 && same(pyco_script_diagnostics_text(compiler), ""));
    CHECK(same(pyco_script_unsupported_feature(compiler), "") && same(pyco_script_fault(compiler), ""));
    pyco_script_destroy_compiler(compiler);
    return program;
}

// ---- calling --------------------------------------------------------------------------------------------------------

static pyco_script_argument_t of_kind(const void *address, uint32_t size, pyco_script_argument_kind_t kind)
{
    const pyco_script_argument_t value = {.address = address, .size = size, .kind = kind};
    return value;
}

static pyco_script_argument_t given(const void *address, uint32_t size)
{
    return of_kind(address, size, PYCO_SCRIPT_ARGUMENT_KIND_VALUE);
}

static pyco_script_function_t found(const pyco_script_program_t *program, const char *name, const char *signature)
{
    pyco_script_reason_t why;
    const pyco_script_function_t function = pyco_script_find(program, name, signature, &why);
    if (function._of == NULL)
    {
        printf("%s\n", why.text);
    }
    CHECK(function._of != NULL && why.length == 0);
    return function;
}

static void print_trap(pyco_script_context_t *context)
{
    const pyco_script_text_t trap = pyco_script_render_trap(context);
    const pyco_script_text_t message = pyco_script_trap_message(context);
    printf("%.*s%.*s\n", (int)trap.length, trap.data, trap.length == 0 ? (int)message.length : 0, message.data);
}

static pyco_script_call_status_t call_int(pyco_script_context_t *context, pyco_script_function_t function, int32_t number, int32_t *result)
{
    const pyco_script_argument_t values[] = {{.address = &number, .size = sizeof(number)}, {.address = result, .size = sizeof(*result)}};
    return pyco_script_call(context, function, values, 2, NULL);
}

static void calls(pyco_script_context_t *context, const pyco_script_program_t *program, world_t *world)
{
    const uint64_t node = 1;
    const int32_t two = 2;
    int32_t gave = 0;
    pyco_script_reason_t why;
    pyco_script_argument_t values[4];
    pyco_script_function_t function = found(program, "everything", "function(node scene.node, by_two int) int");
    values[0] = given(&node, sizeof(node));
    values[1] = given(&two, sizeof(two));
    values[2] = given(&gave, sizeof(gave));
    if (pyco_script_call(context, function, values, 3, NULL) != PYCO_SCRIPT_CALL_STATUS_RETURNED)
    {
        print_trap(context);
    }
    CHECK(gave == 12 && world->left == 1 && world->left_count == 5 && world->speed[1] == 10);

    // The same by the row a host expects it by; none for a name or a signature that isn't there.
    {
        const pyco_script_entry_row_t row = {.name = "hit", .signature = ON_HIT.signature};
        function = pyco_script_find_row(program, &row, NULL);
        CHECK(call_int(context, function, 21, &gave) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 42);
        function = pyco_script_find(program, "nothing", "function()", &why);
        CHECK(function._of == NULL && why.length > 0);
    }

    // A value of the wrong size, one too many, and a function that is none: nothing runs.
    function = found(program, "share", "function(count int) int");
    values[0] = given(&node, sizeof(node));
    values[1] = given(&gave, sizeof(gave));
    gave = 0;
    CHECK(pyco_script_call(context, function, values, 2, NULL) == PYCO_SCRIPT_CALL_STATUS_MISMATCHED && gave == 0);
    CHECK(same(pyco_script_trap_message(context), "`share`: argument 0 takes 4 bytes, and is given 8"));
    values[0] = given(&two, sizeof(two));
    values[2] = values[1];
    CHECK(pyco_script_call(context, function, values, 3, NULL) == PYCO_SCRIPT_CALL_STATUS_MISMATCHED && gave == 0);
    memset(&function, 0, sizeof(function));
    CHECK(pyco_script_call(context, function, values, 2, NULL) == PYCO_SCRIPT_CALL_STATUS_MISMATCHED);

    // Values made for one entry: an array, a map, and a string as a text and as one that was made.
    {
        const int32_t numbers[] = {10, 20, 30};
        const pyco_script_host_type_t map_type = pyco_script_type_spelled("[string: int]");
        const pyco_script_host_type_t array_type = pyco_script_type_spelled("[]int");
        const pyco_script_text_t name = text_from("three");
        const int32_t three = 3;
        void *array = NULL;
        void *map = NULL;
        pyco_script_string_t key = {0};
        function = found(program, "total", "function(values []int, by_name [string: int], name string) int");
        CHECK(pyco_script_make_array(context, program, array_type, numbers, 3, sizeof(int32_t), &array, &why) && why.length == 0);
        CHECK(pyco_script_make_text(context, name, &key, &why));
        CHECK(pyco_script_insert_entry(context, program, map_type, &key, sizeof(key), &three, sizeof(three), &map, &why));
        CHECK(pyco_script_entry_count(&map) == 1);
        {
            uint64_t position = 0;
            const void *key_at = NULL;
            const void *value_at = NULL;
            CHECK(pyco_script_next_entry(&map, &position, &key_at, &value_at) && same(pyco_script_text_of(*(const pyco_script_string_t *)key_at), "three") && *(const int32_t *)value_at == 3);
            CHECK(!pyco_script_next_entry(&map, &position, &key_at, &value_at));
        }
        values[0] = given(&array, sizeof(array));
        values[1] = given(&map, sizeof(map));
        values[2] = of_kind(&name, sizeof(name), PYCO_SCRIPT_ARGUMENT_KIND_TEXT);
        values[3] = given(&gave, sizeof(gave));
        CHECK(pyco_script_call(context, function, values, 4, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 63);
        // They were that entry's, and a wrong size for an element is told.
        CHECK(!pyco_script_make_array(context, program, array_type, numbers, 3, 8, &array, &why) && why.length > 0);
        CHECK(!pyco_script_make_array(context, program, pyco_script_type_spelled("[]nothing"), numbers, 1, 4, &array, &why) && why.length > 0);
    }

    // Two results that hold a string and an array, to read until the next entry, or until they are let go of.
    {
        pyco_script_string_t text = {0};
        void *array = NULL;
        uint32_t count = 0;
        const int32_t *numbers;
        function = found(program, "letters", "function(count int) (string, []int)");
        values[0] = given(&two, sizeof(two));
        values[1] = given(&text, sizeof(text));
        values[2] = given(&array, sizeof(array));
        CHECK(pyco_script_call(context, function, values, 3, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED);
        numbers = (const int32_t *)pyco_script_elements_of(&array, &count);
        CHECK(same(pyco_script_text_of(text), "abab") && count == 2 && numbers[0] == 0 && numbers[1] == 1);
        pyco_script_release_results(context);
    }

    // A call's memory taken from an arena, which leaves the host nothing of it.
    {
        static uint8_t buffer[4096];
        pyco_script_arena_t arena;
        pyco_script_call_options_t options = {0};
        pyco_script_initialize_arena(&arena, buffer, sizeof(buffer));
        options.run_allocator = pyco_script_allocator_of(&arena);
        function = found(program, "counted", "function(count int) int");
        values[0] = given(&two, sizeof(two));
        values[1] = given(&gave, sizeof(gave));
        CHECK(pyco_script_call(context, function, values, 2, &options) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 6);
        CHECK(arena.used > 0);
        pyco_script_reset_arena(&arena);
        CHECK(arena.used == 0);
    }
}

// ---- over the host's own arrays -------------------------------------------------------------------------------------

typedef struct body_t
{
    int32_t kind;
    float at;
    float speed;
} body_t;

static void batches(pyco_script_context_t *context, const pyco_script_program_t *program)
{
    const pyco_script_function_t step = found(program, "step", "function(&mutable at float, speed float, &mutable sum float) float");
    body_t bodies[3] = {{1, 10.0f, 1.0f}, {2, 20.0f, 2.0f}, {3, 30.0f, 3.0f}};
    float twice[3] = {0.0f, 0.0f, 0.0f};
    float total = 0.0f;
    const pyco_script_batch_value_t values[] = {
        {.value = {.address = &bodies[0].at, .size = sizeof(float)}, .stride = sizeof(body_t)},
        {.value = {.address = &bodies[0].speed, .size = sizeof(float)}, .stride = sizeof(body_t)},
        {.value = {.address = &total, .size = sizeof(total)}, .stride = 0},
        {.value = {.address = twice, .size = sizeof(float)}, .stride = sizeof(float)},
    };
    pyco_script_counted_value_t counted[4];
    unsigned index;
    CHECK(pyco_script_run_batch(context, step, 3, values, 4, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED && pyco_script_elements_done(context) == 3);
    CHECK(bodies[0].at == 11.0f && bodies[1].at == 22.0f && bodies[2].at == 33.0f && bodies[2].kind == 3 && bodies[2].speed == 3.0f);
    CHECK(total == 66.0f && twice[0] == 22.0f && twice[1] == 44.0f && twice[2] == 66.0f);
    // The same by how many each has: two of the three, and then counts that don't agree.
    for (index = 0; index < 4; index++)
    {
        counted[index].value = values[index];
        counted[index].count = index == 2 ? PYCO_SCRIPT_SAME_FOR_ALL : 2;
    }
    CHECK(pyco_script_run_counted(context, step, counted, 4, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED && pyco_script_elements_done(context) == 2);
    CHECK(bodies[0].at == 12.0f && bodies[1].at == 24.0f && bodies[2].at == 33.0f && total == 102.0f);
    counted[3].count = 3;
    CHECK(pyco_script_run_counted(context, step, counted, 4, NULL) == PYCO_SCRIPT_CALL_STATUS_MISMATCHED && total == 102.0f);
}

// ---- traps and limits -----------------------------------------------------------------------------------------------

static void traps(pyco_script_context_t *context, const pyco_script_program_t *program, world_t *world)
{
    pyco_script_trap_t trap;
    pyco_script_function_t function = found(program, "shares", "function(count int) int");
    int32_t gave = 7;
    CHECK(call_int(context, function, 0, &gave) == PYCO_SCRIPT_CALL_STATUS_TRAPPED && gave == 7);
    pyco_script_trap(context, &trap);
    CHECK(trap.kind == PYCO_SCRIPT_TRAP_KIND_DIVISION_BY_ZERO && same(trap.name, "division_by_zero") && same(trap.function, "share"));
    CHECK(same(trap.position.file, "main.pyco") && trap.position.line == 28 && trap.position.column == 16 && trap.has_source && !trap.has_element);
    CHECK(pyco_script_trap_frame_count(context) == 2);
    pyco_script_trap_frame(context, 1, &trap);
    CHECK(same(trap.function, "shares") && trap.position.line == 32 && trap.position.column == 12);
    pyco_script_trap_frame(context, 2, &trap);
    CHECK(trap.kind == PYCO_SCRIPT_TRAP_KIND_NONE && trap.function.length == 0);
    CHECK(same(pyco_script_render_trap(context), "division_by_zero in share at main.pyco:28:16\n  called from shares at main.pyco:32:12\n"));

    function = found(program, "careful", "function(health int) int");
    CHECK(call_int(context, function, -3, &gave) == PYCO_SCRIPT_CALL_STATUS_TRAPPED);
    CHECK(same(pyco_script_trap_message(context), "health is -3") && !pyco_script_trap_message_lost(context));

    // One of the host's own, at its second call, from the line that made it.
    {
        const uint64_t node = 2;
        uint64_t parent_of = 0;
        pyco_script_argument_t values[2];
        values[0] = given(&node, sizeof(node));
        values[1] = given(&parent_of, sizeof(parent_of));
        function = found(program, "parents", "function(node scene.node) scene.node");
        CHECK(pyco_script_call(context, function, values, 2, NULL) == PYCO_SCRIPT_CALL_STATUS_TRAPPED && parent_of == 0);
        pyco_script_trap(context, &trap);
        CHECK(trap.kind == PYCO_SCRIPT_TRAP_KIND_HOST_TRAP && same(trap.name, "scene.no_parent") && world->called_line == 82);
    }
    CHECK(pyco_script_call(context, found(program, "starving", "function()"), NULL, 0, NULL) == PYCO_SCRIPT_CALL_STATUS_TRAPPED);
    pyco_script_trap(context, &trap);
    CHECK(trap.kind == PYCO_SCRIPT_TRAP_KIND_OUT_OF_MEMORY);

    // A function of the host's that breaks its row, which isn't the script's to answer for.
    {
        int64_t careless_gave = 0;
        const pyco_script_argument_t result = {.address = &careless_gave, .size = sizeof(careless_gave)};
        CHECK(pyco_script_call(context, found(program, "carelessly", "function() int64"), &result, 1, NULL) == PYCO_SCRIPT_CALL_STATUS_BROKEN_PROMISE && careless_gave == 0);
        CHECK(same(pyco_script_trap_message(context), "scene.careless read argument 0, `number`, as another type than its own"));
    }

    // Limits: the context's, a call's own, and an interrupt asked for before the entry begins.
    {
        const pyco_script_argument_t result = given(&gave, sizeof(gave));
        const pyco_script_call_options_t options = {.step_budget = 1000};
        function = found(program, "endless", "function() int");
        CHECK(pyco_script_call(context, function, &result, 1, &options) == PYCO_SCRIPT_CALL_STATUS_TRAPPED);
        pyco_script_trap(context, &trap);
        CHECK(trap.kind == PYCO_SCRIPT_TRAP_KIND_BUDGET_EXHAUSTED && same(pyco_script_trap_message(context), "its step budget of 1,000 ran out"));
        pyco_script_interrupt(context);
        CHECK(pyco_script_call(context, function, &result, 1, NULL) == PYCO_SCRIPT_CALL_STATUS_TRAPPED);
        pyco_script_trap(context, &trap);
        CHECK(trap.kind == PYCO_SCRIPT_TRAP_KIND_BUDGET_EXHAUSTED && same(pyco_script_trap_message(context), "it was interrupted"));
        // A bound on time: the work of an entry, which `pyco_script_spent` gives, and which ends one past its budget.
        {
            const pyco_script_call_options_t working = {.work_budget = 100000};
            pyco_script_spent_t cost;
            pyco_script_spent(context, &cost);
            CHECK(!cost.work_counted && cost.work == 0 && cost.steps == 1);
            CHECK(pyco_script_call(context, function, &result, 1, &working) == PYCO_SCRIPT_CALL_STATUS_TRAPPED);
            CHECK(same(pyco_script_trap_message(context), "its work budget of 100,000 ran out"));
            pyco_script_spent(context, &cost);
            CHECK(cost.work_counted && cost.work > 100000 && cost.steps > 0 && cost.steps < cost.work);
        }
        function = found(program, "deep", "function(count int) int");
        pyco_script_set_limits(context, 8, 0, 0);
        CHECK(call_int(context, function, 7, &gave) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 7);
        CHECK(call_int(context, function, 8, &gave) == PYCO_SCRIPT_CALL_STATUS_TRAPPED);
        pyco_script_trap(context, &trap);
        CHECK(trap.kind == PYCO_SCRIPT_TRAP_KIND_STACK_OVERFLOW);
        pyco_script_set_limits(context, 0, 0, 0);
        CHECK(call_int(context, function, 8, &gave) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 8);
    }
}

// ---- a state of the host's own --------------------------------------------------------------------------------------

typedef struct mover_t // the script's `mover`
{
    float speed;
    pyco_script_string_t name;
    void *seen;
    spot_t at;
} mover_t;

static bool lies_as_the_script_s(const pyco_script_program_t *program, uint32_t speed_at, pyco_script_reason_t *why)
{
    const pyco_script_field_row_t fields[] = {
        {.name = "speed", .type = {.text = "float"}, .offset = speed_at},
        {.name = "name", .type = {.text = "string"}, .offset = offsetof(mover_t, name)},
        {.name = "seen", .type = {.text = "[]int"}, .offset = offsetof(mover_t, seen)},
        {.name = "at", .type = {.text = "scene.spot"}, .offset = offsetof(mover_t, at)},
    };
    const pyco_script_type_row_t row = {.name = "main.mover", .size = sizeof(mover_t), .alignment = sizeof(void *), .fields = fields, .field_count = 4};
    return pyco_script_has_layout(program, &row, why);
}

static void states(pyco_script_context_t *context, const pyco_script_allocator_t *allocator, const pyco_script_program_t *program)
{
    static const char NEXT[] = "mover :: struct { rank int = 3, name string, speed float64, seen []int }\n\nof :: function(&it mover) int {\n    return it.rank * 100 + it.seen.length() * 10 + it.name.length()\n}\n";
    const pyco_script_shared_type_t row = {.text = "mover"};
    pyco_script_reason_t why;
    const pyco_script_host_type_t mover = pyco_script_type_of_program(program, &row, &why);
    const pyco_script_layout_t layout = pyco_script_layout_of(program, mover);
    const pyco_script_function_t update = pyco_script_find_row(program, &UPDATE, NULL);
    const float half = 0.5f;
    int32_t gave = 0;
    mover_t one = {0};
    mover_t other = {0};
    mover_t third = {0};
    pyco_script_argument_t values[3];
    CHECK(mover._name != 0 && why.length == 0 && layout.size == sizeof(mover_t) && layout.alignment == sizeof(void *));
    CHECK(pyco_script_is_one_type(program, mover, pyco_script_type_spelled("main.mover")) && !pyco_script_is_one_type(program, mover, pyco_script_type_spelled("string")));
    CHECK(lies_as_the_script_s(program, offsetof(mover_t, speed), &why));
    CHECK(!lies_as_the_script_s(program, 4, &why) && why.length > 0);

    CHECK(pyco_script_initialize_value(program, mover, &one, sizeof(one), &why));
    CHECK(one.speed == 1.5f && same(pyco_script_text_of(one.name), "nobody") && one.at.level == LEVEL_LOW && one.at.x == 0.0f);
    CHECK(!pyco_script_initialize_value(program, mover, &one, 8, &why) && says(&why, "`mover` takes 40 bytes, and was given 8"));
    CHECK(pyco_script_assign_text(context, &one.name, text_from("ada"), &why));
    values[0] = of_kind(&one, sizeof(one), PYCO_SCRIPT_ARGUMENT_KIND_OWNED);
    values[1] = given(&half, sizeof(half));
    values[2] = given(&gave, sizeof(gave));
    CHECK(pyco_script_call(context, update, values, 3, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 1);
    CHECK(pyco_script_call(context, update, values, 3, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 2);
    CHECK(one.at.x == 1.5f && same(pyco_script_text_of(one.name), "ada"));

    // A second beside it, which goes on alone; one written over by the other; and one moved into a gap.
    CHECK(pyco_script_copy(context, program, mover, &other, &one, sizeof(one), &why));
    values[0].address = &other;
    CHECK(pyco_script_call(context, update, values, 3, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 3);
    {
        uint32_t count = 0;
        const int32_t *seen = (const int32_t *)pyco_script_elements_of(&one.seen, &count);
        CHECK(count == 2 && seen[0] == 1 && seen[1] == 2);
    }
    CHECK(pyco_script_assign_value(context, program, mover, &one, &other, sizeof(one), &why) && one.at.x == 2.25f);
    pyco_script_take(&third, &one, sizeof(one));
    CHECK(third.at.x == 2.25f && one.at.x == 0.0f && one.name._block == NULL && one.seen == NULL);

    // The script compiled anew, and the state taken into it.
    {
        const pyco_script_compiler_options_t own = {.allocator = allocator};
        pyco_script_compiler_t *compiler = pyco_script_create_compiler(&own);
        pyco_script_program_t *next = NULL;
        const pyco_script_host_type_t next_mover = pyco_script_type_spelled("mover");
        uint64_t state[8] = {0};
        pyco_script_argument_t taken[2];
        CHECK(pyco_script_compile_text(compiler, text_from(NEXT), NULL, &next) == PYCO_SCRIPT_COMPILED_COMPILED);
        pyco_script_destroy_compiler(compiler);
        CHECK(pyco_script_layout_of(next, next_mover).size == 32);
        CHECK(pyco_script_copy_across(context, next, next_mover, state, 32, program, mover, &third, sizeof(third), &why));
        CHECK(why.length > 0);
        taken[0] = given(state, 32);
        taken[1] = given(&gave, sizeof(gave));
        CHECK(pyco_script_call(context, found(next, "of", "function(&it mover) int"), taken, 2, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 333);
        CHECK(pyco_script_destroy_value(context, next, next_mover, state, 32, &why) && state[1] == 0);
        pyco_script_destroy_program(next);
    }
    CHECK(pyco_script_destroy_value(context, program, mover, &other, sizeof(other), &why) && pyco_script_destroy_value(context, program, mover, &third, sizeof(third), NULL));
    CHECK(third.name._block == NULL && third.at.x == 0.0f);
}

// ---- what the program declares --------------------------------------------------------------------------------------

static bool declared(const pyco_script_program_t *program, const char *name, pyco_script_declaration_t *declaration)
{
    const uint32_t count = pyco_script_declaration_count(program);
    uint32_t index;
    for (index = 0; index < count; index++)
    {
        pyco_script_declaration_at(program, index, declaration);
        if (declaration->name.length == strlen(name) && memcmp(declaration->name.data, name, strlen(name)) == 0)
        {
            return true;
        }
    }
    memset(declaration, 0, sizeof(*declaration));
    return false;
}

static void reflection(pyco_script_context_t *context, const pyco_script_program_t *program)
{
    pyco_script_declaration_t mover;
    pyco_script_declaration_t again;
    pyco_script_declaration_t hit;
    pyco_script_member_t member;
    pyco_script_annotation_t annotation;
    pyco_script_position_t position;
    pyco_script_type_info_t information;
    const near_t *range;
    int32_t gave = 0;
    CHECK(declared(program, "mover", &mover) && mover.kind == PYCO_SCRIPT_DECLARED_STRUCTURE && mover.member_count == 4 && mover.exported && !mover.entry);
    CHECK(same(mover.documentation, "What the host keeps of one mover.") && same(mover.module, "main"));
    pyco_script_declaration_of(program, mover.type, &again);
    CHECK(same(again.name, "mover") && again._index == mover._index);
    pyco_script_declared_at(program, &mover, &position);
    CHECK(same(position.file, "main.pyco") && position.line == 5 && position.column == 8);
    pyco_script_type_info(program, mover.type, &information);
    CHECK(information.kind == PYCO_SCRIPT_TYPE_KIND_STRUCTURE && information.size == sizeof(mover_t) && information.has_default && !information.zero_is_default);

    pyco_script_member_at_of_declaration(program, &mover, 0, &member);
    CHECK(member.kind == PYCO_SCRIPT_MEMBER_KIND_FIELD && same(member.name, "speed") && same(member.written, "float") && member.offset == 0);
    CHECK(same(member.documentation, "How far a second takes it."));
    CHECK(pyco_script_annotation_count_of_member(program, &member) == 1);
    pyco_script_annotation_at_of_member(program, &member, 0, &annotation);
    range = (const near_t *)annotation.values;
    CHECK(same(annotation.name, "near") && annotation.size == sizeof(near_t) && range->low == 2 && range->high == 9);
    pyco_script_annotation_named_of_member(program, &member, "far", 0, &annotation);
    CHECK(annotation.name.length == 0 && annotation.values == NULL);

    // A case's payload, walked down in the member itself.
    CHECK(declared(program, "shape", &again) && again.kind == PYCO_SCRIPT_DECLARED_ENUMERATION && again.member_count == 2);
    pyco_script_member_at_of_declaration(program, &again, 1, &member);
    CHECK(member.kind == PYCO_SCRIPT_MEMBER_KIND_ENUM_CASE && same(member.name, "box") && member.value == 1 && member.member_count == 2);
    pyco_script_member_at_of_member(program, &member, 1, &member);
    CHECK(member.kind == PYCO_SCRIPT_MEMBER_KIND_PAYLOAD_FIELD && same(member.name, "height") && member.offset == 8);

    // A constant's value, and a declaration's annotations.
    CHECK(declared(program, "WAVE", &again) && again.kind == PYCO_SCRIPT_DECLARED_CONSTANT);
    {
        uint32_t count = 0;
        const int32_t *wave = (const int32_t *)pyco_script_elements_of(pyco_script_value_of(program, &again), &count);
        CHECK(count == 2 && wave[0] == 3 && wave[1] == 4);
    }
    CHECK(pyco_script_annotation_count_of_declaration(program, &again) == 1);
    pyco_script_annotation_at_of_declaration(program, &again, 0, &annotation);
    range = (const near_t *)annotation.values;
    CHECK(annotation.size == sizeof(near_t) && range->low == 1 && range->high == 5);

    // The function that carries an annotation, found by its declaration.
    CHECK(declared(program, "hit", &hit) && hit.entry && hit.kind == PYCO_SCRIPT_DECLARED_FUNCTION);
    pyco_script_annotation_named_of_declaration(program, &hit, "on_hit", 0, &annotation);
    CHECK(same(annotation.name, "on_hit") && annotation.size == 0);
    CHECK(call_int(context, pyco_script_find_declared(program, &hit, "function(damage int) int", NULL), 4, &gave) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 8);
    CHECK(call_int(context, pyco_script_find_declared_row(program, &hit, &ON_HIT, NULL), 5, &gave) == PYCO_SCRIPT_CALL_STATUS_RETURNED && gave == 10);

    // Questions about nothing.
    pyco_script_declaration_at(program, 1000, &again);
    CHECK(again.kind == PYCO_SCRIPT_DECLARED_NONE && again.name.length == 0);
    pyco_script_member_at_of_declaration(program, NULL, 0, &member);
    CHECK(member.kind == PYCO_SCRIPT_MEMBER_KIND_NONE && pyco_script_annotation_count_of_declaration(program, NULL) == 0 && pyco_script_value_of(program, NULL) == NULL);
}

// ---- mistakes -------------------------------------------------------------------------------------------------------

static void mistakes(void)
{
    static const char BAD[] = "main :: function() int {\n    return missing\n}\n";
    pyco_script_compiler_t *compiler = pyco_script_create_compiler(NULL);
    pyco_script_program_t *program = NULL;
    pyco_script_diagnostic_t diagnostic;
    pyco_script_text_t json;
    pyco_script_host_t *host = pyco_script_create_host(NULL);
    const pyco_script_module_t scene = pyco_script_add_module(host, "scene");
    pyco_script_field_row_t field = {.name = "at", .type = {.text = "int"}, .size = 8};
    const pyco_script_type_row_t row = {.name = "one", .size = 8, .alignment = 4, .fields = &field, .field_count = 1};
    const pyco_script_compile_options_t options = {.host = host};
    CHECK(pyco_script_compile_text(compiler, text_from(BAD), NULL, &program) == PYCO_SCRIPT_COMPILED_FAILED && program == NULL);
    CHECK(pyco_script_diagnostic_count(compiler) == 1);
    pyco_script_diagnostic(compiler, 0, &diagnostic);
    CHECK(same(diagnostic.code, "E0202") && diagnostic.severity == PYCO_SCRIPT_SEVERITY_ERROR && diagnostic.position.line == 2 && diagnostic.position.column == 12 && diagnostic.position.end_column == 19);
    pyco_script_diagnostic(compiler, 1, &diagnostic);
    CHECK(diagnostic.code.length == 0 && diagnostic.severity == PYCO_SCRIPT_SEVERITY_NONE);
    json = pyco_script_diagnostics_json(compiler);
    CHECK(pyco_script_diagnostics_text(compiler).length > 0 && json.length > 0 && json.data[0] == '{');

    // Rows that are wrong, each in the words a C++ host is told it by.
    CHECK(!pyco_script_add_type(scene, NULL));
    CHECK(!pyco_script_add_type(scene, &row));
    field.size = 0;
    field.offset = 8;
    CHECK(!pyco_script_add_type(scene, &row));
    CHECK(pyco_script_add_module(host, "Scene")._host == NULL && !pyco_script_is_valid(host));
    CHECK(same(pyco_script_host_errors(host), "scene: a type with no name: its row is null\nscene.one: the field `at`: it takes 8 bytes, and `int` takes 4\nscene.one: the field `at`: it ends at 12, past the type's 8 bytes\nScene: its name is in lower case, as `max_speed`\n"));
    CHECK(pyco_script_compile_text(compiler, text_from(BAD), &options, &program) == PYCO_SCRIPT_COMPILED_BAD_HOST && pyco_script_diagnostic_count(compiler) == 0);
    pyco_script_destroy_host(host);
    pyco_script_destroy_compiler(compiler);

    // Nothing is destroyed of nothing.
    pyco_script_destroy_host(NULL);
    pyco_script_destroy_compiler(NULL);
    pyco_script_destroy_program(NULL);
    pyco_script_destroy_context(NULL);
}

int main(void)
{
    memory_t memory = {0};
    static world_t world;
    const pyco_script_allocator_t allocator = {.allocate = memory_allocate, .free = memory_free, .user_data = &memory};
    const pyco_script_context_options_t options = {.allocator = &allocator, .user_data = &world};
    pyco_script_host_t *host;
    pyco_script_program_t *program;
    pyco_script_context_t *context;
    CHECK(pyco_script_c_version() == PYCO_SCRIPT_C_VERSION);
    CHECK(pyco_script_heap_allocator()->allocate != NULL && pyco_script_heap_allocator() == pyco_script_heap_allocator());
    host = offered(&allocator, &world);
    program = compiled(&allocator, host);
    pyco_script_destroy_host(host); // the program keeps what it needs of it
    context = pyco_script_create_context(&options);
    if (program != NULL && context != NULL)
    {
        calls(context, program, &world);
        batches(context, program);
        traps(context, program, &world);
        states(context, &allocator, program);
        reflection(context, program);
    }
    pyco_script_destroy_context(context);
    pyco_script_destroy_program(program);
    CHECK(memory.live == 0 && memory.given > 0);
    mistakes();
    printf("a host in C: %u checks, %u wrong\n", checks, wrong);
    return wrong == 0 ? 0 : 1;
}
