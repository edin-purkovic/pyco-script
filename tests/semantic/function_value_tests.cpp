// tests/semantic/function_value_tests.cpp - function values in the checker (12, plans/006-abstraction 01): function
// types where a function value can be and nowhere else (R19), a value never escaping its call (R10), captures and
// their writes (R6, R9), inline functions where a function type is expected (U2, R20), built-ins as values (R18,
// R21), and `sort_by`'s key (R13, U4). The examples of 12 are the spec suite's; these hold what no example shows,
// each diagnostic at its place.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void function_types_stand_only_as_parameters(test::context_t *context)
{
    // R19: a function type is a parameter's own type, an alias's right side used so, or another function type's
    // parameter; anywhere else it is E1103 at the type, and a type where a value goes is E0607 with no fix.
    const program_case_t PROGRAMS[] = {
        _one("a parameter's, an alias's used so, and one inside another's",
             "export comparer :: function(int, int) bool\n\nexport pick :: function(a int, b int, before comparer) int {\n    return if before(a, b) then a else b\n}\n\n"
             "export twice :: function(apply function(function(int) int, int) int, step function(int) int) int {\n    return apply(step, apply(step, 1))\n}\n\n"
             "export main :: function() int {\n    return 0\n}\n",
             ""),
        _one("a field's and a payload's", "export pair :: struct { pick function(int) int }\nexport choice :: enum { one(pick function() int), empty }\n\nexport main :: function() int {\n    return 0\n}\n",
             "E1103 main.pyco:1 `function(int) int`\n  label main.pyco:1 `function(int) int` a function type is written only as a parameter's own type\nE1103 main.pyco:2 `function() int`\n  label main.pyco:2 `function() int` a function type is written only as a parameter's own type\n"),
        _one("an element's, a map's and an optional's", "export take :: function(each []function(), keyed [string: function()], maybe ?function()) {\n}\n\nexport main :: function() int {\n    return 0\n}\n",
             "E1103 main.pyco:1 `function()`\n  label main.pyco:1 `function()` a function type is written only as a parameter's own type\nE1103 main.pyco:1 `function()`\n  label main.pyco:1 `function()` a function type is written only as a parameter's own type\nE1103 main.pyco:1 `function()`\n  label main.pyco:1 `function()` a function type is written only as a parameter's own type\n"),
        _one("a result's", "export make :: function() function() int {\n}\n\nexport main :: function() int {\n    return 0\n}\n", "E1103 main.pyco:1 `function() int`\n  label main.pyco:1 `function() int` a function type is written only as a parameter's own type\n"),
        _one("an alias used outside a parameter", "comparer :: function(int, int) bool\n\nholder :: struct { order comparer }\n\nexport main :: function() int {\n    return 0\n}\n", "E1103 main.pyco:3 `comparer`\n  label main.pyco:3 `comparer` an alias of a function type is written only as a parameter's own type\n"),
        _one("an alias of an alias, used so (AQ397)",
             "change :: function(int) int\nstep :: change\n\napply :: function(value int, transform step) int {\n    return transform(value)\n}\n\nexport main :: function() int {\n    return apply(2, function(v int) int { return v + 1 })\n}\n",
             ""),
        {"an alias of another module's alias, used so (AQ397)",
         {{"shapes.pyco", "export change :: function(int) int\n"},
          {"main.pyco", "import shapes\n\nstep :: shapes.change\n\napply :: function(value int, transform step) int {\n    return transform(value)\n}\n\nexport main :: function() int {\n    return apply(2, function(v int) int { return v + 1 })\n}\n"}},
         2,
         ""},
        _one("an alias of an alias outside a parameter, and a distinct type of either (AQ397)",
             "change :: function(int) int\nstep :: change\nstrict :: distinct change\nstricter :: distinct function(int) int\n\nholder :: struct { order step }\n\nexport main :: function() int {\n    return 0\n}\n",
             "E1103 main.pyco:3 `change`\n  label main.pyco:3 `change` an alias of a function type is written only as a parameter's own type\nE1103 main.pyco:4 `function(int) int`\n  label main.pyco:4 `function(int) int` a function type is written only as a parameter's own type\nE1103 main.pyco:6 `step`\n  label main.pyco:6 `step` an alias of a function type is written only as a parameter's own type\n"),
        _one("a type where a value goes", "export main :: function() int {\n    step := function(int) int\n    return 0\n}\n", "E0607 main.pyco:2 `function(int) int`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void function_values_never_escape(test::context_t *context)
{
    // R10's one routine: E1103 at the value, its label naming the store; a capture of a function value or of a span
    // (Q4), and a value chosen by an expression (U2, R20).
    const program_case_t PROGRAMS[] = {
        _one("stored in a variable", "twice :: function(value int) int {\n    return value * 2\n}\n\nexport main :: function() int {\n    step := twice\n    return 0\n}\n", "E1103 main.pyco:6 `twice`\n  label main.pyco:6 `twice` stored in a variable\n"),
        _one("assigned", "keep :: function(transform function(int) int) int {\n    other := 1\n    other = transform\n    return other\n}\n\nexport main :: function() int {\n    return 0\n}\n", "E1103 main.pyco:3 `transform`\n  label main.pyco:3 `transform` stored in a variable\n"),
        _one("an element", "keep :: function(transform function(int) int) int {\n    all := [transform]\n    return 0\n}\n\nexport main :: function() int {\n    return 0\n}\n", "E1103 main.pyco:2 `transform`\n  label main.pyco:2 `transform` stored in an element\n"),
        _one("returned", "keep :: function(transform function(int) int) int {\n    return transform\n}\n\nexport main :: function() int {\n    return 0\n}\n", "E1103 main.pyco:2 `transform`\n  label main.pyco:2 `transform` returned\n"),
        _one("stored in a constant", "twice :: function(value int) int {\n    return value * 2\n}\n\nSTEP :: twice\n\nexport main :: function() int {\n    return 0\n}\n", "E1103 main.pyco:5 `twice`\n  label main.pyco:5 `twice` stored in a constant\n"),
        _one("captured", "call :: function(action function() int) int {\n    return action()\n}\n\nkeep :: function(transform function(int) int) int {\n    return call(function() int { return transform(1) })\n}\n\nexport main :: function() int {\n    return 0\n}\n", "E1103 main.pyco:6 `transform`\n  label main.pyco:6 `transform` captured\n"),
        _one("a span captured: read by index, by length, looped over and passed on (AQ398)",
             "call :: function(action function() int) int {\n    return action()\n}\n\nsum :: function(&values span[int]) int {\n    return values.length()\n}\n\n"
             "total :: function(&values span[int]) int {\n    return call(function() int {\n        all := values[0] + values.length()\n        for value in values {\n            all += value\n        }\n        return all + sum(values)\n    })\n}\n\n"
             "export main :: function() int {\n    return total([1, 2])\n}\n",
             "E1103 main.pyco:11 `values`\n  label main.pyco:11 `values` captured\nE1103 main.pyco:11 `values`\n  label main.pyco:11 `values` captured\nE1103 main.pyco:12 `values`\n  label main.pyco:12 `values` captured\nE1103 main.pyco:15 `values`\n  label main.pyco:15 `values` captured\n"),
        _one("chosen by an expression",
             "twice :: function(value int) int {\n    return value * 2\n}\n\nthrice :: function(value int) int {\n    return value * 3\n}\n\napply :: function(transform function(int) int) int {\n    return transform(1)\n}\n\n"
             "export main :: function() int {\n    pick := true\n    return apply(if pick then twice else thrice) + apply(match pick {\n        true => twice\n        false => thrice\n    })\n}\n",
             "E1103 main.pyco:15 `twice`\n  label main.pyco:15 `twice` chosen by an expression\nE1103 main.pyco:15 `thrice`\n  label main.pyco:15 `thrice` chosen by an expression\nE1103 main.pyco:16 `twice`\n  label main.pyco:16 `twice` chosen by an expression\nE1103 main.pyco:17 `thrice`\n  label main.pyco:17 `thrice` chosen by an expression\n"),
        _one("an inline function outside an argument", "export main :: function() int {\n    step := function(value int) int { return value }\n    return 0\n}\n", "E1103 main.pyco:2 `function(value int) int { return value }`\n  label main.pyco:2 `function(value int) int { return value }` an inline function stands only as an argument of a function type\n"),
        _one("a method", "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x\n}\n\napply :: function(read function() int) int {\n    return read()\n}\n\nexport main :: function() int {\n    return apply(point{}.get)\n}\n", "E1202 main.pyco:12 `point{}.get`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void captures_are_copies_read_only(test::context_t *context)
{
    // R6, R9: a capture is a read of its variable (02's warnings), by value, and every write of one is E1201 with its
    // note; a variable captured and passed `&mutable` in the same call is no conflict (11).
    const program_case_t PROGRAMS[] = {
        _one("a capture is a use", "call :: function(action function() int) int {\n    return action()\n}\n\nexport main :: function() int {\n    base := 1\n    return call(function() int { return base })\n}\n", ""),
        _one("assigned, compounded, stepped",
             "call :: function(action function()) {\n    action()\n}\n\nexport main :: function() int {\n    count := 0\n    call(function() {\n        count = 1\n        count += 1\n        count++\n    })\n    return count\n}\n",
             "E1201 main.pyco:8 `count`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\nE1201 main.pyco:9 `count`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\nE1201 main.pyco:10 `count`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\n"),
        _one("captured and passed `&mutable` at once",
             "bump_then_call :: function(&mutable counter int, read function() int) int {\n    counter = 100\n    return read()\n}\n\nexport main :: function() int {\n    base := 1\n    return bump_then_call(&mutable base, function() int { return base })\n}\n",
             ""),
        _one("writes of every kind",
             "holder :: struct { items []int }\n\nholder.add :: mutable function() {\n    this.items.push(1)\n}\n\ncall :: function(action function()) {\n    action()\n}\n\nbump :: function(&mutable value int) {\n    value += 1\n}\n\n"
             "export main :: function() int {\n    items := [1]\n    count := 0\n    keeper := holder{}\n    call(function() {\n        items.push(2)\n        bump(&mutable count)\n        keeper.add()\n        for &mutable item in items {\n            item = 0\n        }\n    })\n    return count + items.length()\n}\n",
             "E1201 main.pyco:20 `items`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\nE1201 main.pyco:21 `count`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\nE1201 main.pyco:22 `keeper`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\nE1201 main.pyco:23 `items`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\n"),
        _one("`this` captured, read-only",
             "counter :: struct { step int }\n\ncall :: function(action function() int) int {\n    return action()\n}\n\ncounter.read :: function() int {\n    return call(function() int { return this.step })\n}\n\n"
             "counter.write :: mutable function() int {\n    return call(function() int {\n        this.step = 2\n        return 0\n    })\n}\n\nexport main :: function() int {\n    c := counter{}\n    return c.read() + c.write()\n}\n",
             "E1201 main.pyco:13 `this.step`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\n"),
        _one("a name of an enclosing variable, and a jump out",
             "call :: function(action function(int) int) int {\n    return action(1)\n}\n\nexport main :: function() int {\n    base := 1\n    for step in 0 ..< 2 {\n        _ = call(function(base int) int {\n            step := 2\n            break\n            return base + step\n        })\n    }\n    return base\n}\n",
             "E0201 main.pyco:8 `base`\n  label main.pyco:6 `base` declared here first\nE0201 main.pyco:9 `step`\n  label main.pyco:7 `step` declared here first\nE0405 main.pyco:10 `break`\n"),
        _one("two compared", "keep :: function(first function() int, second function() int) bool {\n    return first == second\n}\n\nexport main :: function() int {\n    return 0\n}\n", "E0302 main.pyco:2 `first == second`\n"),
        _one("a nested capture", "call :: function(action function() int) int {\n    return action()\n}\n\nexport main :: function() int {\n    base := 1\n    return call(function() int {\n        return call(function() int { return base + 1 })\n    })\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_capture_reads_its_variable_where_it_is_made(test::context_t *context)
{
    // AQ393 (11 "Exclusivity", R6): a capture is a copy of its whole variable, made where its inline function is, so
    // in each body between it is a read that every reference loop or binding holding any path of the variable refuses
    // (E1101 at the use as written, labelled at the subject); an inline body's own reference loop over a capture holds
    // it as it holds a variable; the loop's own element captured is a copy of the element, and stays legal.
    const program_case_t PROGRAMS[] = {
        _one("a `&mutable` loop's collection",
             "count :: function(get function() int) int {\n    return get()\n}\n\nexport main :: function() int {\n    values := [1, 2, 3]\n    total := 0\n    for &mutable value in values {\n"
             "        total += count(function() int { return values.length() })\n        value = 0\n    }\n    return total\n}\n",
             "E1101 main.pyco:9 `values`\n  label main.pyco:8 `values` the reference loop holds it here\n  note the inline function captures a copy of all of `values` where it is made: read the part it needs into a local before it\n"),
        _one("an element of a `&` loop's collection",
             "count :: function(get function() int) int {\n    return get()\n}\n\nexport main :: function() int {\n    values := [1, 2, 3]\n    total := 0\n    for &value in values {\n"
             "        total += count(function() int { return values[0] }) + value\n    }\n    return total\n}\n",
             "E1101 main.pyco:9 `values[0]`\n  label main.pyco:8 `values` the reference loop holds it here\n  note the inline function captures a copy of all of `values` where it is made: read the part it needs into a local before it\n"),
        _one("a reference binding's map",
             "count :: function(get function() int) int {\n    return get()\n}\n\nexport main :: function() int {\n    scores := [\"ana\": 1]\n    if &score := scores[\"ana\"] {\n"
             "        return score + count(function() int { return scores.length() })\n    }\n    return 0\n}\n",
             "E1101 main.pyco:8 `scores`\n  label main.pyco:7 `scores[\"ana\"]` the reference binding holds it here\n  note the inline function captures a copy of all of `scores` where it is made: read the part it needs into a local before it\n"),
        _one("another field of the held variable, and `this`",
             "holder :: struct { items []int, step int }\n\ncount :: function(get function() int) int {\n    return get()\n}\n\nholder.sum :: function() int {\n    total := 0\n    for &item in this.items {\n"
             "        total += count(function() int { return this.step }) + item\n    }\n    return total\n}\n\nexport main :: function() int {\n    keep := holder { .items = [1], .step = 2 }\n    total := 0\n    for &item in keep.items {\n"
             "        total += count(function() int { return keep.step }) + item\n    }\n    return total + keep.sum()\n}\n",
             "E1101 main.pyco:10 `this.step`\n  label main.pyco:9 `this.items` the reference loop holds it here\n  note the inline function captures a copy of all of `this` where it is made: read the part it needs into a local before it\nE1101 main.pyco:19 `keep.step`\n  label main.pyco:18 `keep.items` the reference loop holds it here\n  note the inline function captures a copy of all of `keep` where it is made: read the part it needs into a local before it\n"),
        _one("through a nested inline function",
             "count :: function(get function() int) int {\n    return get()\n}\n\nexport main :: function() int {\n    values := [1, 2, 3]\n    total := 0\n    for &value in values {\n"
             "        total += count(function() int {\n            return count(function() int { return values.length() })\n        }) + value\n    }\n    return total\n}\n",
             "E1101 main.pyco:10 `values`\n  label main.pyco:8 `values` the reference loop holds it here\n  note the inline function captures a copy of all of `values` where it is made: read the part it needs into a local before it\n"),
        _one("an inline body's own loop over a capture",
             "count :: function(get function() int) int {\n    return get()\n}\n\nexport main :: function() int {\n    values := [1, 2, 3]\n    return count(function() int {\n        total := 0\n"
             "        for &value in values {\n            total += values.length() + value\n        }\n        return total\n    })\n}\n",
             "E1101 main.pyco:10 `values`\n  label main.pyco:9 `values` the reference loop holds it here\n"),
        _one("a counted element passed `&mutable` beside the capture, which the IR refused before",
             "set_then_get :: function(&mutable slot string, get function() string) string {\n    slot = \"x\"\n    return get()\n}\n\nexport main :: function() int {\n    names := [\"one\", \"two\"]\n    seen := \"\"\n"
             "    for &mutable name in names {\n        seen = set_then_get(&mutable name, function() string { return names[0] })\n    }\n    return seen.length()\n}\n",
             "E1101 main.pyco:10 `names[0]`\n  label main.pyco:9 `names` the reference loop holds it here\n  note the inline function captures a copy of all of `names` where it is made: read the part it needs into a local before it\n"),
        _one("the loop's own element captured",
             "count :: function(get function() int) int {\n    return get()\n}\n\nexport main :: function() int {\n    values := [1, 2, 3]\n    total := 0\n    for &mutable value in values {\n"
             "        total += count(function() int { return value * 10 })\n        value = 0\n    }\n    return total\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_function_parameter_is_passed_by_value(test::context_t *context)
{
    // R25 (AQ399): `&` or `&mutable` on a parameter of a function type, or of an alias of one, is E1203 at the marker,
    // the parameter's type in error after it, so nothing follows: a function's, a method's, an inline function's and
    // a function type's; a scalar `&mutable` parameter inside a function type is no function parameter.
    const program_case_t PROGRAMS[] = {
        _one("a function's, `&` and `&mutable`, and an alias's",
             "change :: function(int) int\n\napply :: function(value int, &transform function(int) int) int {\n    return transform(value)\n}\n\n"
             "store :: function(value int, &mutable transform change) int {\n    return transform(value)\n}\n\nexport main :: function() int {\n    return 0\n}\n",
             "E1203 main.pyco:3 `&`\nE1203 main.pyco:7 `&mutable`\n"),
        _one("a method's and an inline function's",
             "counter :: struct { step int }\n\ncounter.apply :: function(&transform function(int) int) int {\n    return transform(this.step)\n}\n\n"
             "call :: function(action function(function(int) int) int) int {\n    return action(function(value int) int { return value })\n}\n\n"
             "export main :: function() int {\n    return call(function(&inner function(int) int) int { return inner(1) })\n}\n",
             "E1203 main.pyco:3 `&`\nE1203 main.pyco:12 `&`\n"),
        _one("a function type's, and a scalar `&mutable` inside one",
             "apply :: function(run function(&function(int) int) int, bump function(&mutable int)) int {\n    return 0\n}\n\nexport main :: function() int {\n    return 0\n}\n",
             "E1203 main.pyco:1 `&`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void built_ins_take_their_form_from_the_type(test::context_t *context)
{
    // R18, R21: a built-in's form chosen by the expected function type's parameters, its result that type's; none
    // E0506 with its forms; anywhere else E1103. `sort_by`'s key (U4): `function(T) K` or `function(&T) K`, K ordered.
    const program_case_t PROGRAMS[] = {
        _one("forms chosen",
             "import math\nimport strings\n\napply :: function(value float, transform function(float) float) float {\n    return transform(value)\n}\n\n"
             "pair :: function(a int, b int, combine function(int, int) int) int {\n    return combine(a, b)\n}\n\njoin :: function(parts []string, glue function([]string, string) string) string {\n    return glue(parts, \",\")\n}\n\n"
             "parse :: function(text string, reader function(string) ?int8) int8 {\n    return reader(text) ?? 0\n}\n\n"
             "export main :: function() float {\n    _ = pair(1, 2, min) + pair(1, 2, wrapping_add)\n    _ = join([\"a\"], strings.join)\n    _ = parse(\"1\", strings.parse_int[int8])\n    return apply(4.0, math.sqrt)\n}\n",
             ""),
        _one("no form fits", "import math\n\napply :: function(transform function(int) int) int {\n    return transform(4)\n}\n\nexport main :: function() int {\n    return apply(math.sqrt) + apply(min)\n}\n", "E0506 main.pyco:8 `math.sqrt`\n  note `math.sqrt` takes a float or a float vector, by value, and `function(int) int` is none of its forms\nE0506 main.pyco:8 `min`\n  note `min` takes values of one number type, or of one vector type, a scalar of its component standing for one, by value, and `function(int) int` is none of its forms\n"),
        _one("a mode or a type not the parameter's",
             "apply :: function(transform function(int) int) int {\n    return transform(1)\n}\n\nbump :: function(&value int) int {\n    return value + 1\n}\n\nwide :: function(value int64) int {\n    return 0\n}\n\n"
             "export main :: function() int {\n    return apply(bump) + apply(wide)\n}\n",
             "E0506 main.pyco:14 `bump`\n  label main.pyco:1 `transform` this parameter takes `function(int) int`\n  note the parameter takes `function(int) int`, and this is `function(&int) int`\nE0506 main.pyco:14 `wide`\n  label main.pyco:1 `transform` this parameter takes `function(int) int`\n  note the parameter takes `function(int) int`, and this is `function(int64) int`\n"),
        _one("a form by `&`, and a form of another result",
             "by_reference :: function(transform function(&int) int) int {\n    return transform(1)\n}\n\nto_float :: function(transform function(int) float) float {\n    return transform(1)\n}\n\n"
             "export main :: function() int {\n    return by_reference(abs) + int(to_float(abs))\n}\n",
             "E0506 main.pyco:10 `abs`\n  note `abs` takes a number or a vector, by value, and `function(&int) int` is none of its forms\nE0506 main.pyco:10 `abs`\n  note `abs` takes a number or a vector, by value, and `function(int) float` is none of its forms\n"),
        _one("stored", "import math\nimport strings\n\nexport main :: function() int {\n    root := math.sqrt\n    joined := strings.join\n    least := min\n    return 0\n}\n", "E1103 main.pyco:5 `math.sqrt`\n  label main.pyco:5 `math.sqrt` a built-in function is a value only where a function type is expected\nE1103 main.pyco:6 `strings.join`\n  label main.pyco:6 `strings.join` a built-in function is a value only where a function type is expected\nE1103 main.pyco:7 `min`\n  label main.pyco:7 `min` a built-in function is a value only where a function type is expected\n"),
        _one("sort_by's keys",
             "export main :: function() int {\n    values := [3, -1, 2]\n    values.sort_by(abs)\n    values.sort_by(function(value int) int { return -value })\n    values.sort_by(function(&value int) float { return float(value) })\n    return values[0]\n}\n",
             ""),
        _one("sort_by's keys that fit no form",
             "export main :: function() int {\n    values := [3, -1, 2]\n    values.sort_by(function(value int) bool { return value > 0 })\n    values.sort_by(function(value int8) int { return 0 })\n    return values[0]\n}\n",
             "E0506 main.pyco:3 `function(value int) bool { return value > 0 }`\n  note `sort_by` takes a key `function(int) K` or `function(&int) K`, `K` a type `sort` orders, and this is `function(int) bool`\nE0506 main.pyco:4 `function(value int8) int { return 0 }`\n  note `sort_by` takes a key `function(int) K` or `function(&int) K`, `K` a type `sort` orders, and this is `function(int8) int`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_erroneous_calls_arguments_are_judged_by_their_own_errors(test::context_t *context)
{
    // AQ627 with AQ570's rule: an argument of a call that is in error already has no place to be judged against, so an
    // inline function or `none` there is no second error, while an error of its own is still reported.
    struct argument_case_t
    {
        const char *name;
        const char *body;
        const char *listing;
    };
    static const argument_case_t CASES[] = {
        {"no such method", "_ = [1].nope(function(n int) int { return n })", "E0604 main.pyco:2 `nope`\n"},
        {"a string's no such method", "_ = \"a\".nope(function(n int) int { return n })", "E0604 main.pyco:2 `nope`\n"},
        {"too many arguments", "x := [1]\n    x.sort_by(function(n int) int { return n }, 1)", "E0505 main.pyco:3 `x.sort_by(function(n int) int { return n }, 1)`\n"},
        {"a map's", "x := [\"a\": 1]\n    x.clear(function(n int) int { return n })", "E0505 main.pyco:3 `x.clear(function(n int) int { return n })`\n"},
        {"none given to no method", "_ = [1].nope(none)", "E0604 main.pyco:2 `nope`\n"},
        {"a fault of the function's own", "_ = [1].nope(function(n int) int { return n + missing })", "E0604 main.pyco:2 `nope`\nE0202 main.pyco:2 `missing`\n"},
    };
    for (const argument_case_t &given : CASES)
    {
        char text[512];
        snprintf(text, sizeof text, "main :: function() int {\n    %s\n    return 0\n}\n", given.body);
        const program_case_t one = {.name = given.name, .files = {{"main.pyco", text}}, .count = 1, .listing = given.listing};
        run_programs(context, &one, 1, "main", __FILE__, __LINE__);
    }
}
