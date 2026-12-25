// tests/semantic/map_tests.cpp - maps in the checker (plans/005-data 07, 07-1): `[K: V]` where a type goes, literals
// and `[K: V]{}`, a key's hashability (E0904, R3), a constant key written twice (E0906, R10), a key's value read as a
// `?V` and written by assignment, E0905 for a compound assignment or a write through a map's element (R4), the
// methods (R5), the loops (09), `==` (R9), constants folded where one is required, and the text form. These hold the
// diagnostics; every program here that uses a map ends `unsupported` (maps) until 07-1 builds them below the checker,
// its errors reported first (R5).

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void map_literals_take_their_types(test::context_t *context)
{
    // 09 "Types and literals": a literal's key type and value type each as an array literal's elements take theirs,
    // the context's first; a key or a value of another type E0903 at it; `[K: V]{}` the empty map, with values E0606.
    const program_case_t PROGRAMS[] = {
        _one("strings to ints", "main :: function() [string: int] {\n    return [\"ana\": 3, \"bo\": 5]\n}\n", ""),
        _one("the context's types", "main :: function() [int64: float64] {\n    return [1: 2, 3: 4.5]\n}\n", ""),
        _one("a key of another type", "main :: function() int {\n    scores := [\"ana\": 3, 4: 5]\n    return 0\n}\n", "E0903 main.pyco:2 `4`\n"),
        _one("a value of another type", "main :: function() int {\n    scores := [\"ana\": 3, \"bo\": \"five\"]\n    return 0\n}\n", "E0903 main.pyco:2 `\"five\"`\n"),
        _one("the empty map", "EMPTY :: [string: int]{}\n\nmain :: function() ([string: int], [int: []string]) {\n    return EMPTY, [int: []string]{}\n}\n", ""),
        _one("the empty map with values", "main :: function() [string: int] {\n    return [string: int]{1}\n}\n", "E0606 main.pyco:2 `1`\n"),
        _one("maps of maps and of arrays", "main :: function() ([string: [int: bool]], [string: []int]) {\n    return [\"a\": [1: true]], [\"b\": [1, 2]]\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void map_keys_are_hashable_and_written_once(test::context_t *context)
{
    // R3: a key of an integer type, `bool`, `string`, an enum without payloads, a distinct type over one, or a struct
    // or an enum with payloads made only of these; a float, an optional, a result, an array, a fixed array or a map, or
    // a struct holding one, is E0904 at the key's type, its note naming the part by its field path and why. A struct
    // declared after the map's type is checked once its fields are known. R10: a constant key written twice is E0906 at
    // the later, by value, a struct's too; equal keys that are not constants are no error.
    const program_case_t PROGRAMS[] = {
        _one("every hashable kind", "level :: enum { low, high }\nmeters :: distinct int\ncell :: struct { x int, y int, name string, open bool, at level }\n"
                                    "pick :: enum { empty, one(c cell, m meters) }\n\n"
                                    "main :: function() int {\n    a := [int8: int]{}\n    b := [bool: int]{}\n    c := [level: int]{}\n    d := [meters: int]{}\n    e := [cell: int]{}\n"
                                    "    f := [pick: int]{}\n    g := [uint64: string]{}\n    return a.length() + b.length() + c.length() + d.length() + e.length() + f.length() + g.length()\n}\n",
             ""),
        _one("a float", "main :: function() int {\n    weights := [float: int]{}\n    return weights.length()\n}\n",
             "E0904 main.pyco:2 `float`\n  note a float is not hashable: NaN is unequal to itself and -0.0 equal to 0.0, so neither could be found again reliably\n"),
        _one("a float deep in a struct, declared after the map's type", "main :: function() int {\n    seen := [spot: int]{}\n    return seen.length()\n}\n\nspot :: struct { name string, at place }\n\nplace :: struct { x int, y float }\n",
             "E0904 main.pyco:2 `spot`\n  note `spot.at.y` is `float`, and a float is not hashable: NaN is unequal to itself and -0.0 equal to 0.0, so neither could be found again reliably\n"),
        _one("a payload's float", "shape :: enum { empty, circle(r float) }\n\nmain :: function() int {\n    seen := [shape: int]{}\n    return seen.length()\n}\n",
             "E0904 main.pyco:4 `shape`\n  note `shape.circle.r` is `float`, and a float is not hashable: NaN is unequal to itself and -0.0 equal to 0.0, so neither could be found again reliably\n"),
        _one("an optional", "main :: function() int {\n    seen := [?int: int]{}\n    return seen.length()\n}\n",
             "E0904 main.pyco:2 `?int`\n  note an optional is not hashable: `scores[key]` already gives `none` for a key that is absent\n"),
        _one("an array in a struct", "group :: struct { names []string }\n\nmain :: function() int {\n    seen := [group: int]{}\n    return seen.length()\n}\n",
             "E0904 main.pyco:4 `group`\n  note `group.names` is `[]string`, and a container is not hashable: its hash and its comparison would cost its whole length at every lookup\n"),
        _one("a map as a key", "f :: function(table [[int: int]: int]) int {\n    return table.length()\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0904 main.pyco:1 `[int: int]`\n  note a container is not hashable: its hash and its comparison would cost its whole length at every lookup\n"),
        _one("a literal's float keys", "main :: function() int {\n    seen := [1.5: 1]\n    return seen.length()\n}\n",
             "E0904 main.pyco:2 `1.5`\n  note a float is not hashable: NaN is unequal to itself and -0.0 equal to 0.0, so neither could be found again reliably\n"),
        _one("a constant key twice", "main :: function() int {\n    counts := [\"a\": 1, \"b\": 2, \"a\": 3]\n    return counts.length()\n}\n", "E0906 main.pyco:2 `\"a\"`\n"),
        _one("a constant key three times", "main :: function() int {\n    counts := [1: 1, 1: 2, 2: 2, 1: 3]\n    return counts.length()\n}\n", "E0906 main.pyco:2 `1`\nE0906 main.pyco:2 `1`\n"),
        _one("constant struct keys twice", "cell :: struct { x int, name string }\n\nmain :: function() int {\n    seen := [cell { .x = 1, .name = \"a\" }: 1, cell { .x = 1, .name = \"b\" }: 2, cell { .x = 1, .name = \"a\" }: 3]\n    return seen.length()\n}\n",
             "E0906 main.pyco:4 `cell { .x = 1, .name = \"a\" }`\n"),
        _one("equal keys that are not constants", "main :: function() int {\n    a := \"x\"\n    b := \"x\"\n    counts := [a: 1, b: 2]\n    return counts.length()\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void map_values_are_read_and_written(test::context_t *context)
{
    // 09 "Indexing and slicing", R4: `scores[key]` is a `?V`, its key adapting to the key type (E0316 otherwise); a
    // map has no slices (E0914); `scores[key] = value` inserts or replaces, its map written, so a map that can't be
    // assigned is the variable's own error. A compound assignment or an increment of a map's element is E0905, and so
    // is a write through one: a field, an element, a writing method's call, a `&mutable` argument (R4, E0905 widened).
    const program_case_t PROGRAMS[] = {
        _one("a read is an optional", "main :: function() (?int, int) {\n    scores := [\"ana\": 3]\n    return scores[\"ana\"], scores[\"bo\"] ?? 0\n}\n", ""),
        _one("a key of the wrong type", "main :: function() ?int {\n    scores := [\"ana\": 3]\n    return scores[1]\n}\n", "E0316 main.pyco:3 `1`\n"),
        _one("a slice of a map", "main :: function() int {\n    scores := [\"ana\": 3]\n    part := scores[0 ..< 1]\n    return 0\n}\n", "E0914 main.pyco:3 `scores[0 ..< 1]`\n"),
        _one("an insert and a replace", "main :: function() [string: int] {\n    scores := [\"ana\": 3]\n    scores[\"bo\"] = 5\n    scores[\"ana\"] = 4\n    return scores\n}\n", ""),
        _one("an insert of the wrong type", "main :: function() [string: int] {\n    scores := [\"ana\": 3]\n    scores[\"bo\"] = \"five\"\n    return scores\n}\n", "E0316 main.pyco:3 `\"five\"`\n"),
        _one("an insert into a by-value parameter", "f :: function(scores [string: int]) {\n    scores[\"bo\"] = 5\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0507 main.pyco:2 `scores`\n  note a by-value parameter is the caller's value, copied: make it `&mutable` for the caller's variable to change, or copy it into a local\n"),
        _one("a compound assignment", "main :: function() [string: int] {\n    counts := [\"a\": 1]\n    counts[\"a\"] += 1\n    return counts\n}\n", "E0905 main.pyco:3 `counts[\"a\"] += 1`\n"),
        _one("an increment", "main :: function() [string: int] {\n    counts := [\"a\": 1]\n    counts[\"a\"]++\n    return counts\n}\n", "E0905 main.pyco:3 `counts[\"a\"]++`\n"),
        _one("a field written through", "point :: struct { x int }\n\nmain :: function() [string: point] {\n    spots := [\"a\": point{}]\n    spots[\"a\"].x = 1\n    return spots\n}\n",
             "E0905 main.pyco:5 `spots[\"a\"].x`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
        _one("an element written through", "main :: function() [string: []int] {\n    lists := [\"a\": [1]]\n    lists[\"a\"][0] = 2\n    return lists\n}\n",
             "E0905 main.pyco:3 `lists[\"a\"][0]`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
        _one("a writing method through", "main :: function() [string: []int] {\n    lists := [\"a\": [1]]\n    lists[\"a\"].push(2)\n    return lists\n}\n",
             "E0905 main.pyco:3 `lists[\"a\"].push(2)`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
        _one("a `mutable` method through an optional step (AQ620)", "point :: struct { x int }\n\npoint.move :: mutable function() {\n    this.x += 1\n}\n\nmain :: function() [string: point] {\n    spots := [\"a\": point{}]\n    spots[\"a\"]?.move()\n    return spots\n}\n",
             "E0905 main.pyco:9 `spots[\"a\"]?.move()`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
        _one("a `mutable` member through one (AQ620)", "mover :: interface { move :: mutable function() int }\n\npoint :: struct { x int }\n\npoint.move :: mutable function() int {\n    this.x += 1\n    return this.x\n}\n\nmain :: function() int {\n    movers := [[string: mover]{}]\n    movers[0][\"a\"] = point{}\n    return movers[0][\"a\"]?.move() ?? 0\n}\n",
             "E0905 main.pyco:13 `movers[0][\"a\"]?.move()`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
        _one("a `&mutable` argument through", "grow :: function(&mutable items []int) {\n    items.push(1)\n}\n\nmain :: function() [string: []int] {\n    lists := [\"a\": [1]]\n    grow(&mutable lists[\"a\"])\n    return lists\n}\n",
             "E0905 main.pyco:7 `lists[\"a\"]`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
        // AQ260: through `this` in a mutable method, as through a variable: an insert of the map's value type, and
        // E0905 for a compound assignment and a write through the map's element, a field or an element (on 29cc9ee
        // E0802 and E0914).
        _one("an insert through `this`", "point :: struct { x int }\n\ntally :: struct { counts [string: int], spots [string: point] }\n\ntally.add :: mutable function(word string) {\n    this.counts[word] = 1\n}\n\nmain :: function() int {\n    t := tally {}\n    t.add(\"a\")\n    return t.counts.length()\n}\n", ""),
        _one("an insert of the wrong type through `this`", "point :: struct { x int }\n\ntally :: struct { counts [string: int], spots [string: point] }\n\ntally.add :: mutable function(word string) {\n    this.counts[word] = \"one\"\n}\n\nmain :: function() int {\n    t := tally {}\n    t.add(\"a\")\n    return t.counts.length()\n}\n", "E0316 main.pyco:6 `\"one\"`\n"),
        _one("a compound assignment through `this`", "point :: struct { x int }\n\ntally :: struct { counts [string: int], spots [string: point] }\n\ntally.add :: mutable function(word string) {\n    this.counts[word] += 1\n}\n\nmain :: function() int {\n    t := tally {}\n    t.add(\"a\")\n    return t.counts.length()\n}\n", "E0905 main.pyco:6 `this.counts[word] += 1`\n"),
        _one("a field written through `this`'s map", "point :: struct { x int }\n\ntally :: struct { counts [string: int], spots [string: point] }\n\ntally.add :: mutable function(word string) {\n    this.spots[word].x = 1\n}\n\nmain :: function() int {\n    t := tally {}\n    t.add(\"a\")\n    return t.counts.length()\n}\n", "E0905 main.pyco:6 `this.spots[word].x`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
        _one("an element written through `this`'s map", "holder :: struct { lists [string: []int] }\n\nholder.set :: mutable function(w string) {\n    this.lists[w][0] = 2\n}\n\nmain :: function() int {\n    h := holder { .lists = [\"a\": [5]] }\n    h.set(\"a\")\n    return h.lists.length()\n}\n", "E0905 main.pyco:4 `this.lists[w][0]`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void map_methods_loops_and_equality_are_checked(test::context_t *context)
{
    // R5: `length()` an `int`, `contains(key)` a `bool`, `remove(key)` a `?V` and `clear()`, each writing its receiver
    // (E0609 for one that can't be assigned), `keys()` a `[]K` and `values()` a `[]V`; a key of the wrong type E0316;
    // `len()` and the others E0911. 09's loops: `for value in scores`, `for key, value in scores`, `&` and `&mutable`
    // before the value, E0909 over a temporary and E0915 over a map that can't be assigned. R9: `==` and `!=`, any
    // other comparison E0302.
    const program_case_t PROGRAMS[] = {
        _one("every method", "main :: function() (int, bool, ?int, []string, []int) {\n    scores := [\"ana\": 3, \"bo\": 5]\n    n := scores.length()\n    has := scores.contains(\"ana\")\n"
                             "    taken := scores.remove(\"bo\")\n    keys := scores.keys()\n    values := scores.values()\n    scores.clear()\n    return n, has, taken, keys, values\n}\n",
             ""),
        _one("a key of the wrong type", "main :: function() bool {\n    scores := [\"ana\": 3]\n    return scores.contains(3)\n}\n", "E0316 main.pyco:3 `3`\n"),
        _one("a writing method on a by-value parameter", "f :: function(scores [string: int]) {\n    scores.clear()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0609 main.pyco:2 `scores`\n"),
        _one("a size spelled otherwise", "main :: function() int {\n    scores := [\"ana\": 3]\n    return scores.len()\n}\n", "E0911 main.pyco:3 `len`\n"),
        _one("a method that maps lack", "main :: function() int {\n    scores := [\"ana\": 3]\n    scores.push(1)\n    return 0\n}\n", "E0604 main.pyco:3 `push`\n"),
        _one("the loops", "main :: function() (int, string) {\n    scores := [\"ana\": 3, \"bo\": 5]\n    total := 0\n    names := \"\"\n    for value in scores {\n        total += value\n    }\n"
                          "    for name, value in scores {\n        names += name\n        total += value\n    }\n    for &mutable value in scores {\n        value += 1\n    }\n    return total, names\n}\n",
             ""),
        _one("a reference loop over a temporary", "main :: function() int {\n    total := 0\n    for &value in [\"a\": 1] {\n        total += value\n    }\n    return total\n}\n", "E0909 main.pyco:3 `[\"a\": 1]`\n"),
        _one("a `&mutable` loop over a by-value parameter", "f :: function(scores [string: int]) {\n    for &mutable value in scores {\n        value = 0\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0915 main.pyco:2 `scores`\n"),
        _one("equality", "main :: function() (bool, bool) {\n    a := [\"x\": 1]\n    b := [\"x\": 1]\n    return a == b, a != b\n}\n", ""),
        _one("a length() in a body is no constant (18, AQ244)", "main :: function() int {\n    return 7 / ([\"a\": 1].length() - 1)\n}\n", ""),
        _one("an order", "main :: function() bool {\n    a := [\"x\": 1]\n    return a < a\n}\n", "E0302 main.pyco:3 `a < a`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void map_reference_bindings_are_checked(test::context_t *context)
{
    // R20: `if &value := scores[key]` and `if &mutable value := scores[key]`, `else if` and an `else` that inserts;
    // E0916 for a value that is no map's index, an optional or an array's element; E0909 for a temporary map; E0915
    // for a `&mutable` binding into a map that can't be assigned, each at the map (AQ259); E1101 for the map used in
    // the block, labelled as the binding's; and E0408 for a `&` binding written.
    const program_case_t PROGRAMS[] = {
        _one("the forms, the `else` inserting", "main :: function() (int, [string: []int]) {\n    scores := [\"ana\": 3]\n    groups := [string: []int]{}\n    total := 0\n    if &score := scores[\"ana\"] {\n        total += score\n    }\n    if &mutable score := scores[\"bo\"] {\n        score += 1\n    } else if &mutable other := scores[\"ana\"] {\n        other *= 2\n    } else {\n        scores[\"bo\"] = 1\n    }\n    if &mutable group := groups[\"a\"] {\n        group.push(1)\n    } else {\n        groups[\"a\"] = [1]\n    }\n    return total, groups\n}\n",
             ""),
        _one("a binding of an optional", "find :: function() ?int {\n    return 3\n}\n\nmain :: function() int {\n    maybe := find()\n    if &value := maybe {\n        return value\n    }\n    return 0\n}\n",
             "E0916 main.pyco:7 `maybe`\n"),
        _one("a binding of an array's element", "main :: function() int {\n    values := [1, 2]\n    if &value := values[0] {\n        return value\n    }\n    return 0\n}\n",
             "E0916 main.pyco:3 `values[0]`\n"),
        _one("a binding into a temporary map", "main :: function() int {\n    if &value := [\"a\": 1][\"a\"] {\n        return value\n    }\n    return 0\n}\n",
             "E0909 main.pyco:2 `[\"a\": 1]`\n"),
        _one("a binding into a call's map", "make :: function() [string: int] {\n    return [\"a\": 1]\n}\n\nmain :: function() int {\n    if &value := make()[\"a\"] {\n        return value\n    }\n    return 0\n}\n",
             "E0909 main.pyco:6 `make()`\n"),
        _one("a `&mutable` binding into a by-value parameter", "f :: function(scores [string: int]) int {\n    if &mutable value := scores[\"a\"] {\n        value = 0\n    }\n    return scores.length()\n}\n\nmain :: function() int {\n    return f([\"a\": 1])\n}\n",
             "E0915 main.pyco:2 `scores`\n"),
        _one("a `&mutable` binding into a constant", "BASE :: [\"a\": 1]\n\nmain :: function() int {\n    if &mutable value := BASE[\"a\"] {\n        value = 0\n    }\n    return 0\n}\n",
             "E0915 main.pyco:4 `BASE`\n"),
        _one("a `&mutable` binding into `this` in a plain method", "tally :: struct { counts [string: int] }\n\ntally.bump :: function() int {\n    if &mutable count := this.counts[\"a\"] {\n        count += 1\n    }\n    return this.counts.length()\n}\n\nmain :: function() int {\n    t := tally{ .counts = [\"a\": 1] }\n    return t.bump()\n}\n",
             "E0915 main.pyco:4 `this.counts`\n"),
        _one("the map used inside the block", "main :: function() int {\n    scores := [\"a\": 1]\n    if &value := scores[\"a\"] {\n        return value + scores.length()\n    }\n    return 0\n}\n",
             "E1101 main.pyco:4 `scores`\n  label main.pyco:3 `scores[\"a\"]` the reference binding holds it here\n"),
        _one("a `&` binding written", "main :: function() int {\n    scores := [\"a\": 1]\n    if &value := scores[\"a\"] {\n        value = 2\n    }\n    return scores.length()\n}\n",
             "E0408 main.pyco:4 `value`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void map_constants_fold(test::context_t *context)
{
    // 18: a literal of constants is a constant, and a key's value, `length()`, `==` and the text form of one fold where
    // a constant is required: `none` for a key that is absent, `==` in any order (R9), the text in insertion order and
    // the empty map with its type (10).
    const program_file_t files[] = {
        {"main.pyco", "SCORES :: [\"ana\": 3, \"bo\": 5]\nANA :: SCORES[\"ana\"] ?? 0\nCY :: SCORES[\"cy\"] ?? -1\nCOUNT :: SCORES.length()\nSAME :: SCORES == [\"bo\": 5, \"ana\": 3]\n"
                      "OTHER :: SCORES == [\"bo\": 5, \"ana\": 4]\nTEXT :: \"{SCORES} {[string: int]{}} {[1: [true: \"x\"]]}\"\n\n"
                      "main :: function() (int, int, int, bool, bool, string) {\n    return ANA, CY, COUNT, SAME, OTHER, TEXT\n}\n"},
    };
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "", "a constant map's parts"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "ANA", "3"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "CY", "-1"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "COUNT", "2"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "SAME", "true"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "OTHER", "false"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "TEXT", "\"[\\\"ana\\\": 3, \\\"bo\\\": 5] [string: int]{} [1: [true: \\\"x\\\"]]\""));
    destroy_program(&compiled);
}
