// tests/ir/map_tests.cpp - maps in the IR (plans/005-data 07, 07-1): what each form computes, by the interpreter and
// again optimized (runs_as), each expected outcome what docs/language/09 says the program does, on the case's tracking
// allocator, so a count left over fails it.

#include "programs.h"

#include <string.h>

using namespace pyco_script;

struct _map_row_t
{
    const char *name;
    const char *text;
    const char *expected;
};

void maps_run_as_values(test::context_t *context)
{
    // 09's literals, `scores[key]` as a `?V`, an insert and a replace, the methods, the by-value loops in insertion
    // order, `==` in any order (R9) and the text form (10); 11's value semantics, a copy shared until one side changes
    // it (R8); 18's constant maps, copied out and changed; and R10's equal keys that are not constants.
    const _map_row_t ROWS[] = {
        {"a literal, its length and a read", "main :: function() ([string: int], int, int, int) {\n    scores := [\"ana\": 3, \"bo\": 5]\n    return scores, scores.length(), scores[\"ana\"] ?? 0, scores[\"cy\"] ?? -1\n}\n",
         "returned [\"ana\": 3, \"bo\": 5], 2, 3, -1"},
        {"the empty map", "main :: function() ([string: int], int) {\n    scores := [string: int]{}\n    return scores, scores.length()\n}\n", "returned [string: int]{}, 0"},
        {"an insert keeps its order, a replace its place",
         "main :: function() [string: int] {\n    scores := [\"ana\": 3]\n    scores[\"cy\"] = 1\n    scores[\"bo\"] = 5\n    scores[\"ana\"] = 4\n    return scores\n}\n",
         "returned [\"ana\": 4, \"cy\": 1, \"bo\": 5]"},
        {"remove gives the value and a reinsert goes last",
         "main :: function() (?int, ?int, [string: int]) {\n    scores := [\"ana\": 3, \"bo\": 5, \"cy\": 1]\n    taken := scores.remove(\"ana\")\n    missing := scores.remove(\"zed\")\n    scores[\"ana\"] = 7\n"
         "    return taken, missing, scores\n}\n",
         "returned ?int { 3, true }, ?int { 0, false }, [\"bo\": 5, \"cy\": 1, \"ana\": 7]"},
        {"contains, keys, values and clear",
         "main :: function() (bool, bool, []string, []int, int) {\n    scores := [\"ana\": 3, \"bo\": 5]\n    keys := scores.keys()\n    values := scores.values()\n    has := scores.contains(\"bo\")\n"
         "    lacks := scores.contains(\"cy\")\n    scores.clear()\n    return has, lacks, keys, values, scores.length()\n}\n",
         "returned true, false, [\"ana\", \"bo\"], [3, 5], 0"},
        {"the by-value loops in insertion order",
         "main :: function() (int, string) {\n    scores := [\"bo\": 5, \"ana\": 3]\n    scores[\"cy\"] = 1\n    total := 0\n    order := \"\"\n    for value in scores {\n        total += value\n    }\n"
         "    for name, value in scores {\n        order += \"{name}{value} \"\n    }\n    return total, order\n}\n",
         "returned 9, \"bo5 ana3 cy1 \""},
        {"a loop walks the map as it began",
         "main :: function() (int, [int: int]) {\n    counts := [1: 1, 2: 2]\n    seen := 0\n    for key, value in counts {\n        counts[key + 10] = value\n        seen += 1\n    }\n    return seen, counts\n}\n",
         "returned 2, [1: 1, 2: 2, 11: 1, 12: 2]"},
        {"a copy is shared until one side changes it",
         "main :: function() ([string: int], [string: int]) {\n    first := [\"a\": 1]\n    second := first\n    second[\"b\"] = 2\n    first[\"a\"] = 9\n    return first, second\n}\n",
         "returned [\"a\": 9], [\"a\": 1, \"b\": 2]"},
        {"equality in any order",
         "main :: function() (bool, bool, bool) {\n    a := [\"x\": 1, \"y\": 2]\n    b := [\"y\": 2, \"x\": 1]\n    c := [\"x\": 1, \"y\": 3]\n    return a == b, a == c, a != c\n}\n", "returned true, false, true"},
        {"the text form", "main :: function() (string, string) {\n    scores := [\"ana\": 4, \"cy\": 1]\n    empty := [int: bool]{}\n    return \"{scores}\", \"{empty}\"\n}\n",
         "returned \"[\"ana\": 4, \"cy\": 1]\", \"[int: bool]{}\""},
        {"a literal of values made at run time, equal keys keep the first's place (R10)",
         "make :: function(first string, second string) [string: int] {\n    return [first: 1, \"z\": 2, second: 3]\n}\n\nmain :: function() ([string: int], [string: int]) {\n    return make(\"a\", \"b\"), make(\"a\", \"a\")\n}\n",
         "returned [\"a\": 1, \"z\": 2, \"b\": 3], [\"a\": 3, \"z\": 2]"},
        {"a constant map copied out and changed",
         "SCORES :: [\"ana\": 3, \"bo\": 5]\n\nmain :: function() ([string: int], [string: int], int) {\n    mine := SCORES\n    mine[\"cy\"] = 1\n    return SCORES, mine, SCORES[\"bo\"] ?? 0\n}\n",
         "returned [\"ana\": 3, \"bo\": 5], [\"ana\": 3, \"bo\": 5, \"cy\": 1], 5"},
        {"struct keys and struct values",
         "cell :: struct { x int, name string }\n\npoint :: struct { x int, y int }\n\nmain :: function() (int, ?point, [cell: point]) {\n    spots := [cell { .x = 1, .name = \"a\" }: point { .x = 2, .y = 3 }]\n"
         "    spots[cell { .x = 1, .name = \"b\" }] = point { .x = 4, .y = 5 }\n    spots[cell { .x = 1, .name = \"a\" }] = point { .x = 6, .y = 7 }\n    return spots.length(), spots[cell { .x = 1, .name = \"b\" }], spots\n}\n",
         "returned 2, ?point { point { 4, 5 }, true }, [cell { 1, \"a\" }: point { 6, 7 }, cell { 1, \"b\" }: point { 4, 5 }]"},
        {"maps of arrays and of maps",
         "main :: function() ([string: []int], [int: [string: bool]], int) {\n    lists := [\"a\": [1, 2]]\n    lists[\"b\"] = [3]\n    nested := [1: [\"x\": true]]\n    inner := nested[1] ?? [string: bool]{}\n"
         "    inner[\"y\"] = false\n    nested[2] = inner\n    return lists, nested, (lists[\"a\"] ?? []int{}).length()\n}\n",
         "returned [\"a\": [1, 2], \"b\": [3]], [1: [\"x\": true], 2: [\"x\": true, \"y\": false]], 2"},
        {"enum keys and integer keys of every width",
         "level :: enum { low, high }\n\nmain :: function() (int, int, int) {\n    by_level := [level.low: 1, level.high: 2]\n    small := [int8(-1): 5, int8(1): 6]\n    wide := [uint64(18446744073709551615): 7]\n"
         "    return by_level[level.high] ?? 0, small[int8(-1)] ?? 0, wide[uint64(18446744073709551615)] ?? 0\n}\n",
         "returned 2, 5, 7"},
        // A key a `match` whose arm binds a payload, in an insert and a lookup (005/07-1's generator found it).
        {"a key by a match's binding",
         "level :: enum { low, high(a int) }\n\nmain :: function() ([int: int], int) {\n    m := [int: int]{}\n    x := level.high(4)\n    m[match x {\n        .low => -3\n        .high(y) => y\n    }] = 1\n"
         "    return m, m[match x {\n        .low => 0\n        .high(y) => y\n    }] ?? 0\n}\n",
         "returned [4: 1], 1"},
        // A struct's map field laid out as one word by the checker too (its `_type_layout`'s map arm; before it, the
        // checker's depth by shape and its layout disagreed and it asserted), copied with its struct and changed apart.
        {"a struct holding a map",
         "bag :: struct { name string, counts [string: int], total int }\n\nmain :: function() (bag, int) {\n    held := bag { .name = \"a\", .counts = [\"x\": 1], .total = 2 }\n    held.counts[\"y\"] = 3\n"
         "    copied := held\n    copied.counts[\"z\"] = 4\n    return held, copied.counts.length()\n}\n",
         "returned bag { \"a\", [\"x\": 1, \"y\": 3], 2 }, 3"},
        // R7: a reference loop over a map, its values where they are: a `&` loop reads them, a `&mutable` one writes
        // a scalar back and a record in place, its key by value; and, the auditor's condition, a shared map with a
        // removed entry before its live ones, made its own before the loop's first position, so each step names the
        // entry it writes and the other holder keeps its own.
        {"a `&` loop reads values in place", "main :: function() int {\n    scores := [\"a\": 1, \"b\": 2]\n    total := 0\n    for &value in scores {\n        total += value\n    }\n    return total\n}\n", "returned 3"},
        {"a `&mutable` loop writes scalar values", "main :: function() [string: int] {\n    scores := [\"a\": 1, \"b\": 2, \"c\": 3]\n    for key, &mutable value in scores {\n        if key == \"b\" {\n            continue\n        }\n        value *= 10\n    }\n    return scores\n}\n",
         "returned [\"a\": 10, \"b\": 2, \"c\": 30]"},
        {"a `&mutable` loop writes record values in place", "point :: struct { x int, y int }\n\nmain :: function() [string: point] {\n    spots := [\"a\": point { .x = 1, .y = 2 }, \"b\": point { .x = 3, .y = 4 }]\n    for &mutable spot in spots {\n        spot.x += 100\n    }\n    return spots\n}\n",
         "returned [\"a\": point { 101, 2 }, \"b\": point { 103, 4 }]"},
        {"a shared map with a removed entry, scalar values", "main :: function() ([string: int], [string: int]) {\n    scores := [\"a\": 1, \"b\": 2, \"c\": 3]\n    _ = scores.remove(\"a\")\n    kept := scores\n    for &mutable value in scores {\n        value += 100\n    }\n    return scores, kept\n}\n",
         "returned [\"b\": 102, \"c\": 103], [\"b\": 2, \"c\": 3]"},
        {"a shared map with a removed entry, record values", "point :: struct { x int, y int }\n\nmain :: function() ([string: point], [string: point]) {\n    spots := [\"a\": point { .x = 1, .y = 2 }, \"b\": point { .x = 3, .y = 4 }, \"c\": point { .x = 5, .y = 6 }]\n    _ = spots.remove(\"a\")\n    kept := spots\n    for &mutable spot in spots {\n        spot.y = 0\n    }\n    return spots, kept\n}\n",
         "returned [\"b\": point { 3, 0 }, \"c\": point { 5, 0 }], [\"b\": point { 3, 4 }, \"c\": point { 5, 6 }]"},
    };
    for (const _map_row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void a_map_grows_and_shrinks_through_many_keys(test::context_t *context)
{
    // R1, R2: a thousand keys inserted, every other removed, the rest read back in order, and a queue's shape (insert
    // one, remove the oldest) through ten thousand turns; each as the oracle holds it.
    const char *const TEXT = "main :: function() (int, int, int, int) {\n    numbers := [int: int]{}\n    for index in 0 ..< 1000 {\n        numbers[index] = index * 2\n    }\n"
                             "    for index in 0 ..< 1000 by 2 {\n        _ = numbers.remove(index)\n    }\n    total := 0\n    first := -1\n    for key, value in numbers {\n"
                             "        total += value\n        if first < 0 {\n            first = key\n        }\n    }\n    queue := [int: int]{}\n    for turn in 0 ..< 10000 {\n"
                             "        queue[turn] = turn\n        if turn >= 10 {\n            _ = queue.remove(turn - 10)\n        }\n    }\n    return numbers.length(), first, total, queue.length()\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, TEXT, {.recursion_limit = 64, .step_budget = 10000000}, "returned 500, 1, 500000, 10", "a map through many keys"));
}

void a_position_naming_no_entry_traps(test::context_t *context)
{
    // R22: a position no live entry holds, past the map's two entries or negative, which `map_next` never gives and no
    // source reaches, traps `index_out_of_bounds` at the loop's `for` on the interpreter too, as on the evaluator and
    // the VM (tests/vm/map_tests.cpp). The program is built from text, then the key's or the value's read is given a
    // constant position by hand.
    const char *const TEXT = "main :: function() int {\n    scores := [1: 10, 2: 20]\n    total := 0\n    for key, value in scores {\n        total += key + value\n    }\n    return total\n}\n";
    const ir::opcode_t READS[2] = {ir::opcode_t::map_key_at, ir::opcode_t::map_value_at};
    const int64_t POSITIONS[2] = {2, -1};
    for (uint32_t read = 0; read < 2; read++)
    {
        for (uint32_t place = 0; place < 2; place++)
        {
            built_program_t built = {};
            build_text(context->allocator, TEXT, &built);
            PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.entry >= 0);
            ir::function_t *function = &built.ir.functions.data[built.ir.entry];
            uint32_t found = 0;
            uint32_t given = function->values.count;
            bool kept = core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::constant, .type = ir::TYPE_INT32, .owner = 0, .index = 0, .bits = static_cast<uint64_t>(POSITIONS[place])});
            for (uint32_t index = 0; index < function->instructions.count && kept; index++)
            {
                const ir::instruction_t &row = function->instructions.data[index];
                if (row.opcode == READS[read])
                {
                    function->operands.data[row.first_operand] = ir::value_t{given};
                    found++;
                }
            }
            PYCO_SCRIPT_REQUIRE(context, kept && found == 1);
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_CHECK(context, run_text(context, &built, {.recursion_limit = 64, .step_budget = 1000}, &out));
            bool trapped = core::equal(core::view(&out), core::text("trapped with index_out_of_bounds at 4:5"));
            if (!trapped)
            {
                printf("%s at %lld: %.*s\n", read == 0 ? "a key's read" : "a value's read", static_cast<long long>(POSITIONS[place]), static_cast<int>(out.bytes.count), out.bytes.data);
            }
            PYCO_SCRIPT_CHECK(context, trapped);
            core::destroy(&out.bytes);
            destroy(&built);
        }
    }
}

void a_maps_text_is_dumped_by_its_kind(test::context_t *context)
{
    // AQ249: the dump names a map's text type by its kind, from the one list of kinds (text_kinds.inc); before it, the
    // dump's own names stopped at `fixed` and read past them (UBSan's find on sanitize).
    built_program_t built = {};
    build_text(context->allocator, "main :: function() string {\n    scores := [\"ana\": 3]\n    return \"{scores}\"\n}\n", &built);
    PYCO_SCRIPT_REQUIRE(context, built.built);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, ir_dump(&built, &out));
    const char *const NAMED = ", text map";
    bool named = memmem(out.bytes.data, out.bytes.count, NAMED, strlen(NAMED)) != nullptr;
    if (!named)
    {
        printf("a map's text: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, named);
    core::destroy(&out.bytes);
    destroy(&built);
}

void a_map_written_through_this_builds(test::context_t *context)
{
    // AQ260: an insert into a map that is a field of `this`, in a mutable method, built a `map_insert` whose operand
    // was no value.
    built_program_t built = {};
    build_text(context->allocator, "tally :: struct { counts [string: int] }\n\ntally.add :: mutable function(word string) {\n    this.counts[word] = 1\n}\n\nmain :: function() int {\n    words := tally {}\n    words.add(\"a\")\n    return words.counts[\"a\"] ?? 0\n}\n", &built);
    if (!built.built)
    {
        printf("AQ260: %.*s\n", static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
        core::string_builder_t dump = {.bytes = {.allocator = context->allocator}};
        if (built.compiled && ir_dump(&built, &dump))
        {
            printf("%.*s\n", static_cast<int>(dump.bytes.count), dump.bytes.data);
        }
        core::destroy(&dump.bytes);
    }
    PYCO_SCRIPT_REQUIRE(context, built.built);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, run_text(context, &built, {.recursion_limit = 64, .step_budget = 1000}, &out));
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&out), core::text("returned 1")));
    core::destroy(&out.bytes);
    destroy(&built);
}
