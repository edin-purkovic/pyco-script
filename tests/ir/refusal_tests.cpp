// tests/ir/refusal_tests.cpp - a refusal at every allocation of the IR's pipeline (D8, on 07-1's three early defects):
// the IR built, every function verified, run, optimized with the verifier after each pass, and run again, on a
// program that reaches every allocating path of the builder, refused at each allocation in turn. A refusal there must
// end the pipeline as a refusal, with nothing leaked, and never as an assert, a violation or another outcome; on
// `sanitize`, a read past an array a refused push left short would show.

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// A function of sixteen parameters of four types and one result, declared first, so the signatures' types grow at a
// parameter of a one-result function, where a refusal absorbed would shift the signature (07-1's D1); a defer chain
// left by `return`, `break` and `continue`, so it ends in a `switch` of three cases, and by a labelled `break` and
// `continue` from an inner loop; calls with two results and a `&mutable` write-back; an `else if` chain; an endless
// loop left by `break` past a `continue`; and an `assert`.
static const char EVERY_PATH[] = "mixed :: function(a int, b float, c bool, d int64, e int, f float, g bool, h int64, i int, j float, k bool, l int64, m int, n float, o bool, p int64) int {\n"
                                 "    if c && g && k && o {\n        return a + e + i + m + int(d + h + l + p)\n    }\n    return int(b + f + j + n)\n}\n\n"
                                 "pair :: function(value int, &mutable total int) (int, int) {\n    total += value\n    return value * 2, value + 1\n}\n\n"
                                 "classify :: function(value int) int {\n    if value < 0 {\n        return -1\n    } else if value == 0 {\n        return 0\n    } else if value < 10 {\n"
                                 "        return 1\n    } else {\n        return 2\n    }\n}\n\n"
                                 "find :: function(limit int) int {\n    total := 0\n    for index in 0 ..< limit {\n        defer { total += 100 }\n        if index == 3 {\n"
                                 "            return index + total\n        }\n        if index == 1 {\n            continue\n        }\n        if index > 5 {\n            break\n        }\n"
                                 "        total += index\n    }\n    return total\n}\n\n"
                                 "main :: function() int {\n    total := 0\n    sum := 0\n    outer: for index in 0 ..< 4 {\n        defer { sum += 1 }\n"
                                 "        for inner in 0 ..< 3 {\n            if inner == 2 {\n                continue outer\n            }\n            if index == 3 {\n"
                                 "                break outer\n            }\n            doubled, next := pair(inner, &mutable total)\n"
                                 "            sum += doubled + next + classify(index - 1)\n        }\n    }\n    count := 0\n    while {\n        count++\n"
                                 "        if count == 2 {\n            continue\n        }\n        if count > 3 {\n            break\n        }\n    }\n"
                                 "    assert(count == 4)\n    return sum + total + count + find(10) + mixed(1, 2.0, true, 4, 5, 6.0, true, 8, 9, 10.0, true, 12, 13, 14.0, true, 16)\n}\n";

enum class _ended_t : uint32_t
{
    whole,
    refused,
    faulted, // a violation, or a run that reached a function not built
};

// The pipeline on `built`'s compiled program into `ir`, whose allocator `before` and `after` share: built, verified,
// run into `before`, optimized, and run into `after`. How it ended, and why when it faulted.
static _ended_t _through(built_program_t *built, ir::program_t *ir, interpreter::outcome_t *before, interpreter::outcome_t *after, core::string_builder_t *why)
{
    // A refusal is the allocator's, a fault ours (AQ469): never read as one another.
    ir::built_t constructed = ir::build_program(&built->model, &built->program, &built->registry, &built->diagnostics, ir);
    if (constructed != ir::built_t::built)
    {
        PYCO_SCRIPT_UNUSED(constructed == ir::built_t::refused || core::append(why, core::text("the builder faulted (AQ469)")));
        return constructed == ir::built_t::refused ? _ended_t::refused : _ended_t::faulted;
    }
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 100000};
    // The program's tables, its equality marks made again among them, which an allocator may refuse (AQ447).
    ir::verified_t tables = ir::verify_program(ir, why);
    if (tables != ir::verified_t::held)
    {
        return tables == ir::verified_t::refused ? _ended_t::refused : _ended_t::faulted;
    }
    for (uint32_t step = 0; step < 2; step++)
    {
        for (uint32_t function = 0; function < ir->functions.count; function++)
        {
            ir::verified_t verified = step == 0 ? ir::verify(ir, function, why) : ir::optimize(ir, function, why);
            if (verified != ir::verified_t::held)
            {
                return verified == ir::verified_t::refused ? _ended_t::refused : _ended_t::faulted;
            }
        }
        interpreter::ran_t ran = interpreter::run(ir, static_cast<uint32_t>(ir->entry), {.data = nullptr, .count = 0}, limits, step == 0 ? before : after);
        if (ran != interpreter::ran_t::ran)
        {
            return ran == interpreter::ran_t::refused ? _ended_t::refused : _ended_t::faulted;
        }
    }
    return _ended_t::whole;
}

static ir::program_t _empty_ir(const allocator_t *allocator)
{
    return {.allocator = allocator, .functions = {.allocator = allocator}, .types = {.allocator = allocator}, .modes = {.allocator = allocator}, .module_paths = {.allocator = allocator}, ._by_symbol = {.allocator = allocator}, .entry = -1};
}

// `text` through the pipeline from an allocator refused at each allocation in turn: true when every refusal ends clean.
static bool _sweep(test::context_t *context, const char *text)
{
    const ir_file_t file = {"main.pyco", text};
    built_program_t built = {};
    compile_program(context->allocator, context->allocator, &file, 1, true, &built);
    bool built_whole = built.compiled && build_ir(&built);
    PYCO_SCRIPT_CHECK(context, built_whole);
    if (!built_whole)
    {
        destroy(&built);
        return false;
    }
    ir::destroy(&built.ir);
    built.ir = _empty_ir(context->allocator);
    // Whole, it runs alike at both levels, as every run does.
    core::string_builder_t why = {.bytes = {.allocator = context->allocator}};
    interpreter::outcome_t expected = {.allocator = context->allocator};
    interpreter::outcome_t optimized = {.allocator = context->allocator};
    bool whole = _through(&built, &built.ir, &expected, &optimized, &why) == _ended_t::whole;
    PYCO_SCRIPT_CHECK(context, whole && expected.trap == ir::trap_t::none && interpreter::same(&expected, &optimized, &why));
    interpreter::destroy(&optimized);
    bool clean = whole;
    uint64_t refused = 1;
    for (; refused < 100000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        const allocator_t *allocator = core::allocator_of(&tracking);
        ir::program_t ir = _empty_ir(allocator);
        interpreter::outcome_t before = {.allocator = allocator};
        interpreter::outcome_t after = {.allocator = allocator};
        core::clear(&why);
        _ended_t ended = _through(&built, &ir, &before, &after, &why);
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        if (reached)
        {
            clean = ended == _ended_t::refused && why.bytes.count == 0;
        }
        else
        {
            clean = ended == _ended_t::whole && interpreter::same(&expected, &before, &why) && interpreter::same(&before, &after, &why);
        }
        if (!clean)
        {
            printf("refusing allocation %llu of the IR's: ended %u, %s: %.*s\n%s", static_cast<unsigned long long>(refused), static_cast<uint32_t>(ended), reached ? "refused" : "whole", static_cast<int>(why.bytes.count),
                   why.bytes.data, text);
        }
        interpreter::destroy(&after);
        interpreter::destroy(&before);
        ir::destroy(&ir);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    core::destroy(&why);
    interpreter::destroy(&expected);
    destroy(&built);
    return clean && refused >= 2 && refused < 100000;
}

// Field paths of two and three fields, read, written and returned (005/01): a refusal of the paths' first push leaves
// a place counting a field that was never pushed, which the next field must not read (AQ81).
static const char FIELD_PATHS[] = "point :: struct { x int, y int }\ninner :: struct { spot point, z int }\nouter :: struct { w int, held inner }\n\n"
                                  "main :: function() int {\n    o := outer{}\n    o.held.spot.y = 4\n    o.held.z = o.held.spot.y + 1\n    return o.held.spot.y + o.held.z\n}\n";

// Every builder path of results and of patterns joined by `|` (005/04-2, AQ125: a refused temporary in a result's `??`
// left a place of no type, whose structure was asked): `fail` through a deferred block, the wrapping into `ok` and
// several values made into it, `try` of one value and of several, `must`, `??`, the guard, `if a, b :=`, `is` with a
// binding, `match` on a result, equality, a result's `T{}`, and alternatives whose shared binding joins as a block's
// parameter.
static const char RESULT_PATHS[] = "problem :: enum { low, high(code int) }\npoint :: struct { x int, y int }\noutcome :: int or problem\n"
                                   "shape :: enum { circle(r int), square(r int), empty }\n\n"
                                   "parse :: function(n int) int or problem {\n    seen := 0\n    defer {\n        seen += 1\n        assert(seen > 0)\n    }\n"
                                   "    if n < 0 {\n        fail problem.high(n)\n    }\n    return n * 2\n}\n\n"
                                   "split :: function(n int) (int, point) or problem {\n    if n == 0 {\n        fail problem.low\n    }\n    return n, point { .x = n, .y = 1 }\n}\n\n"
                                   "sum :: function(n int) int or problem {\n    a, p := try split(n)\n    b := try parse(a)\n    return b + p.x\n}\n\n"
                                   "size :: function(s shape) int {\n    return match s {\n        .circle(r) | .square(r) => r\n        .empty => 0\n    }\n}\n\n"
                                   "main :: function() int {\n    total := 0\n    if a, p := split(3) {\n        total += a + p.y\n    }\n    v := parse(2) else {\n        return -1\n    }\n"
                                   "    w, q := must(split(4))\n    k := outcome{}\n    total += (parse(-1) ?? 7) + must(parse(5)) + v + w + q.x + (sum(6) ?? 0) + (k ?? 0)\n"
                                   "    if parse(1) is .ok(x) {\n        total += x\n    }\n    m := match parse(3) {\n        .ok(z) => z\n        .failed(_) => 0\n    }\n"
                                   "    same := if parse(1) == parse(1) then 1 else 0\n    return total + m + same + size(shape.square(4)) + size(shape.circle(2))\n}\n";

// Every builder path of optionals (005/04-1), which 04-1's sweep held none of (04-2b's verification: a refusal in
// `?.` asked its place's type once the builder had stopped): `?.` on a field and on a mutable method, `??`, `if :=`
// with `else if`, the guard, `must`, `try`, the checked built-ins, `none`, `?T{}`, equality, and an optional struct.
static const char OPTIONAL_PATHS[] = "counter :: struct { value int }\n\ncounter.advance :: mutable function() {\n    this.value += 1\n}\n\n"
                                     "half :: function(n int) ?int {\n    if n % 2 != 0 {\n        return none\n    }\n    return n / 2\n}\n\n"
                                     "quarter :: function(n int) ?int {\n    h := try half(n)\n    return checked_add(h / 2, 0)\n}\n\n"
                                     "main :: function() int {\n    total := 0\n    maybe := ?counter{}\n    maybe = counter{}\n    maybe?.advance()\n"
                                     "    total += maybe?.value ?? 0\n    if v := half(4) {\n        total += v\n    } else if w := half(6) {\n        total += w\n    }\n"
                                     "    g := half(8) else {\n        return -1\n    }\n    empty := ?int{}\n    total += g + must(half(2)) + (quarter(8) ?? 0) + (checked_mul(3, 4) ?? 0)\n"
                                     "    same := if half(2) == half(2) && empty == none then 1 else 0\n    return total + same\n}\n";

// Every builder path of strings (005/05-1), held as each half's are (05-strings.md's Verification): a literal and "",
// `+` joined into a temporary and into a declaration's slot, a chain of three, `+=` on a variable and on a field,
// `==` and the orderings, `length()`, `byte(i)` and a slice of each kind, each with its receiver kept and in place, a
// `for` over the characters with one name and with two, with `break` and `continue`, and a string in a struct, an
// enum's payload and an optional, passed down and returned.
static const char STRING_PATHS[] = "named :: struct { name string, count int }\ntoken :: enum { word(text string), none_yet }\n\n"
                                   "echo :: function(text string) string {\n    return text + \"!\"\n}\n\n"
                                   "main :: function() int {\n    a := \"ab\"\n    b := a + \"c\"\n    t := echo(a) + b + \"\"\n    t += b\n    n := named { .name = a, .count = 1 }\n    n.name += \"x\"\n"
                                   "    k := token.word(b)\n    maybe := ?string{}\n    maybe = t\n    total := a.length() + int(t.byte(0)) + b[0 ..< 1].length() + b[0 ..= 1].length()\n"
                                   "    total += int(echo(a).byte(total - total)) + echo(b)[total - total ..< 1].length()\n"
                                   "    for character in t {\n        if character == 98 {\n            continue\n        }\n        total += 1\n    }\n"
                                   "    for offset, character in b {\n        total += offset\n        if offset > 0 {\n            break\n        }\n    }\n"
                                   "    same := if a == b || (a < b && b >= a) then 1 else 0\n    word := match k {\n        .word(text) => text\n        .none_yet => \"\"\n    }\n"
                                   "    kind := match t {\n        \"ab\" | r\"x\" => 1\n        \"\" => 2\n        _ => 3\n    }\n    found := if b is \"abc\" then 1 else 0\n"
                                   "    return total + same + word.length() + (maybe ?? \"\").length() + n.name.length() + kind + found\n}\n";

// Every builder path of 05-2 (interpolation, the text form, the methods, the trap messages), held as each half's are:
// an interpolation of a string part appended directly and of every kind of form (a scalar with a specifier, a struct,
// an enum with and without a payload, an optional, a result, a distinct type), each method, directly and through `?.`
// on a `?string`, chained too (AQ142), `assert`'s message and `must`'s on a result, with and without its own, and on an
// optional.
static const char TEXT_PATHS[] = "point :: struct { x int, label string }\nshape :: enum { circle(r float64), dot }\nlevel :: enum { low, high }\n"
                                 "meters :: distinct float64\nproblem :: enum { negative }\n\n"
                                 "check :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.negative\n    }\n    return n\n}\n\n"
                                 "half :: function(n int) ?int {\n    if n % 2 != 0 {\n        return none\n    }\n    return n / 2\n}\n\n"
                                 "main :: function() int {\n    word := \" ab c \"\n    p := point { .x = 3, .label = word }\n    maybe := ?int{}\n    maybe = 4\n"
                                 "    text := \"{word}:{p.x:05}:{p}:{shape.circle(2.5)}:{shape.dot}:{level.high}:{maybe}:{check(2)}:{meters(1.5)}:{2.5:.2}\"\n"
                                 "    assert(text.length() > 0, \"made {text.length()} bytes\")\n"
                                 "    total := must(check(1), \"checked {p.x}\") + must(check(2)) + must(half(4), \"halved\")\n"
                                 "    found := text.find(\"ab\") ?? -1\n"
                                 "    total += found + (if text.contains(\":\") && text.starts_with(\" \") && text.ends_with(\"5\") then 1 else 0)\n"
                                 "    held := ?string{}\n    held = word\n    total += (held?.find(\"b\") ?? 0) + (held?.trim()?.length() ?? 0) + int(held?.byte(0) ?? 0)\n"
                                 "    total += if held?.contains(\"a\") ?? false then 1 else 0\n"
                                 "    return total + word.trim().length()\n}\n";

// Every builder path of dynamic arrays (005/06-1), held as each half's are (06-arrays.md's Verification): literals of
// scalars, strings, structs and arrays, a constant array and its element, `[]T{}`, an element read and stored, a
// scalar's and a record's, compound and `++`, a string element appended, a slice of each kind, `length()`, `push` and
// `pop` of a scalar and of a record, a by-value `for` with one name and with two over scalars and records, `==` and
// `!=`, an array's text form and `split`.
static const char ARRAY_PATHS[] = "point :: struct { x int, y int }\nPRIMES :: [2, 3, 5]\n\n"
                                  "main :: function() int {\n    items := [1, 2, 3]\n    words := [\"a\", \"bc\"]\n    spots := [point { .x = 1 }, point{}]\n    grid := [[1], [2, 3]]\n"
                                  "    empty := []int{}\n    items[0] = 4\n    items[1] += 2\n    items[2]++\n    words[1] += \"d\"\n    spots[1] = point { .y = 5 }\n"
                                  "    spot := spots[0]\n    row := grid[1]\n    items.push(7)\n    spots.push(spot)\n    last := items.pop()\n    taken := spots.pop()\n"
                                  "    total := items[1] + PRIMES[2] + spot.x + row[0] + last + taken.x + items[0 ..< 2].length() + items[1 ..= 2].length() + empty.length()\n"
                                  "    for value in items {\n        total += value\n    }\n    for index, each in spots {\n        total += index + each.y\n    }\n"
                                  "    for word in words {\n        total += word.length()\n    }\n    parts := \"a,b\".split(\",\")\n    text := \"{items} {words}\"\n"
                                  "    same := if items == [4, 4, 4] && grid != [[1]] then 1 else 0\n    return total + parts.length() + text.length() + same\n}\n";

// An array of a scalar as the first structure laid out with a field (005/06 R36, on the spec fuzz's catch at 06-2a):
// the structures pass's first push into its layout list is the array's, so refused it leaves the list empty, which the
// array's depth must not read. Every program above lays out a struct, or an optional's payload row, first.
static const char ARRAY_FIRST[] = "main :: function() int {\n    values := [1, 2, 3]\n    return values.length() + values[1]\n}\n";
// A fixed array of a scalar as the first structure laid out with a field (AQ241): its push is the layout list's first,
// so refused it leaves the list empty, which the fixed array's layout reads (`laid`'s first element) unless the pass
// stops at the refusal. R25 made an array row read nothing of the list, so ARRAY_FIRST no longer reaches that read;
// an optional's payload row is laid out before the optional, so no optional's push is the list's first.
static const char FIXED_FIRST[] = "main :: function() int {\n    cells := [3]int{}\n    cells[1] = 4\n    return cells[1] + cells.length()\n}\n";

// Function values (plans/006-abstraction 01): a call through a parameter, a module function and an inline function
// with captures made at a call, `this` captured, a built-in's made function, and `sort_by`'s keys: every array of the
// IR program they reach, its signatures, its own names and its captures' and made functions' maps, freed by
// ir::destroy as the sweep holds (AQ389).
static const char FUNCTION_VALUE_PATHS[] = "counter :: struct { step int, label string }\n\n"
                                           "each :: function(values []int, change function(int) int) []int {\n    result := []int{}\n    for value in values {\n        result.push(change(value))\n    }\n    return result\n}\n\n"
                                           "counter.added :: function(values []int) []int {\n    return each(values, function(value int) int { return value + this.step + this.label.length() })\n}\n\n"
                                           "twice :: function(value int) int {\n    return value * 2\n}\n\n"
                                           "main :: function() int {\n    tens := counter { .step = 10, .label = \"x\" }\n    values := tens.added([3, -1, 2])\n    values.sort_by(abs)\n    doubled := each(values, twice)\n    return doubled[0]\n}\n";

void a_refusal_anywhere_in_the_ir_ends_clean(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, _sweep(context, FUNCTION_VALUE_PATHS));
    PYCO_SCRIPT_CHECK(context, _sweep(context, TEXT_PATHS));
    PYCO_SCRIPT_CHECK(context, _sweep(context, EVERY_PATH));
    PYCO_SCRIPT_CHECK(context, _sweep(context, FIELD_PATHS));
    PYCO_SCRIPT_CHECK(context, _sweep(context, RESULT_PATHS));
    PYCO_SCRIPT_CHECK(context, _sweep(context, OPTIONAL_PATHS));
    PYCO_SCRIPT_CHECK(context, _sweep(context, STRING_PATHS));
    PYCO_SCRIPT_CHECK(context, _sweep(context, ARRAY_PATHS));
    PYCO_SCRIPT_CHECK(context, _sweep(context, ARRAY_FIRST));
    PYCO_SCRIPT_CHECK(context, _sweep(context, FIXED_FIRST));
    PYCO_SCRIPT_CHECK(context, _sweep(context, NODE_PATHS_TEXT));
    // A `for` after `selections` choices of three blocks and `plain` of two, so across them its header is the block
    // whose push grows the blocks (the 16th): a refused header is never read as made (AQ32's class, I1).
    bool clean = true;
    for (uint32_t selections = 0; selections < 6 && clean; selections++)
    {
        for (uint32_t plain = 0; plain < 3 && clean; plain++)
        {
            char text[1024] = "main :: function() int {\n    total := 0\n";
            for (uint32_t index = 0; index < selections; index++)
            {
                strcat(text, "    if total > 3 {\n        total += 1\n    } else {\n        total -= 1\n    }\n");
            }
            for (uint32_t index = 0; index < plain; index++)
            {
                strcat(text, "    if total > 5 {\n        total += 2\n    }\n");
            }
            strcat(text, "    for index in 0 ..< 3 {\n        total += index\n    }\n    return total\n}\n");
            clean = _sweep(context, text);
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
    // A `?.` after `selections` choices of three blocks, so across them the push that grows the blocks lands in the
    // step's own join, region and branch: a refusal there stops the builder before the step asks its place's type
    // (AQ126, which OPTIONAL_PATHS alone, its blocks' growth elsewhere, never reached).
    for (uint32_t selections = 0; selections < 16 && clean; selections++)
    {
        char text[2048] = "point :: struct { x int }\n\nmain :: function() int {\n    total := 0\n    maybe := ?point{}\n    maybe = point { .x = 2 }\n";
        for (uint32_t index = 0; index < selections; index++)
        {
            strcat(text, "    if total > 3 {\n        total += 1\n    } else {\n        total -= 1\n    }\n");
        }
        strcat(text, "    return total + (maybe?.x ?? 0)\n}\n");
        clean = _sweep(context, text);
    }
    PYCO_SCRIPT_CHECK(context, clean);
    // A string `for` after `selections` choices of three blocks, so across them the push that grows the blocks lands
    // in its header, joins and region (005/05-1); and a join, a slice and a byte after `strings` locals, each a slot,
    // a constant's copy and its access, so across them the slots', the instructions' and the accesses' growth lands in
    // their temporaries and accesses.
    for (uint32_t selections = 0; selections < 16 && clean; selections++)
    {
        char text[2048] = "main :: function() int {\n    total := 0\n    text := \"aé\"\n";
        for (uint32_t index = 0; index < selections; index++)
        {
            strcat(text, "    if total > 3 {\n        total += 1\n    } else {\n        total -= 1\n    }\n");
        }
        strcat(text, "    for offset, character in text {\n        total += character + offset\n    }\n    return total\n}\n");
        clean = _sweep(context, text);
    }
    for (uint32_t strings = 0; strings < 16 && clean; strings++)
    {
        char text[2048] = "main :: function() int {\n    total := 1\n    text := \"ab\"\n";
        for (uint32_t index = 0; index < strings; index++)
        {
            char line[64] = {};
            snprintf(line, sizeof(line), "    s%u := \"x\"\n", index);
            strcat(text, line);
        }
        strcat(text, "    joined := text + text\n    return joined[total ..< 3].length() + int(joined.byte(total))\n}\n");
        clean = _sweep(context, text);
    }
    // A string `match` and `is` after `selections` choices of three blocks, so the blocks' growth lands in its chain of
    // tests, and after `strings` locals, so the slots' growth lands in an arm's constant's temporary (005/05-2 R23).
    for (uint32_t count = 0; count < 16 && clean; count++)
    {
        for (uint32_t kind = 0; kind < 2 && clean; kind++)
        {
            char text[2048] = "main :: function() int {\n    total := 0\n    text := \"ab\"\n";
            for (uint32_t index = 0; index < count; index++)
            {
                char line[96] = {};
                snprintf(line, sizeof(line), kind == 0 ? "    if total > 3 {\n        total += 1\n    } else {\n        total -= 1\n    }\n" : "    s%u := \"x\"\n", index);
                strcat(text, line);
            }
            strcat(text, "    total += match text {\n        \"a\" | \"ab\" => 1\n        \"\" => 2\n        _ => 3\n    }\n    return total + (if text is \"b\" | \"c\" then 1 else 0)\n}\n");
            clean = _sweep(context, text);
        }
    }
    // An interpolation, a method, directly and through `?.`, and `must`'s and `assert`'s messages after `count` choices
    // of three blocks, `count` string locals, or `count` structs each written by an interpolation, so across them the
    // blocks', the slots' and the instructions' growth, and the text types' and their children's, lands in each of
    // their paths (005/05-2).
    for (uint32_t count = 0; count < 16 && clean; count++)
    {
        for (uint32_t kind = 0; kind < 3 && clean; kind++)
        {
            char text[8192] = "problem :: enum { negative }\n";
            for (uint32_t index = 0; kind == 2 && index < count; index++)
            {
                char line[96] = {};
                snprintf(line, sizeof(line), "t%u :: struct { v int, w float64 }\n", index);
                strcat(text, line);
            }
            strcat(text, "\ncheck :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.negative\n    }\n    return n\n}\n\n"
                         "main :: function() int {\n    total := 0\n    word := \"ab\"\n");
            for (uint32_t index = 0; index < count; index++)
            {
                char line[160] = {};
                snprintf(line, sizeof(line),
                         kind == 0   ? "    if total > 3 {\n        total += 1\n    } else {\n        total -= 1\n    }\n"
                         : kind == 1 ? "    s%u := \"x\"\n"
                                     : "    total += \"{t%u{}}\".length()\n",
                         index);
                strcat(text, line);
            }
            strcat(text, "    made := \"{word}{total:3}{check(1)}\"\n    assert(made.length() > 0, \"made {total}\")\n"
                         "    total += must(check(2), \"two {word}\") + (made.find(\"b\") ?? 0) + made.trim().length()\n    held := ?string{}\n    held = made\n"
                         "    total += (held?.find(\"b\") ?? 0) + (held?.trim()?.length() ?? 0)\n    return total\n}\n");
            clean = _sweep(context, text);
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
    // An array's index, element store and slice after `selections` choices of three blocks, so across them the push
    // that grows the blocks lands in each one's temporaries and accesses; and a `push` and a by-value `for` after
    // `arrays` array locals, each a slot and a constant's copy, so the slots' growth lands in the loop's snapshot and
    // its element's slot (005/06-1).
    for (uint32_t count = 0; count < 16 && clean; count++)
    {
        for (uint32_t kind = 0; kind < 2 && clean; kind++)
        {
            char text[4096] = "point :: struct { x int }\n\nmain :: function() int {\n    total := 1\n    items := [1, 2, 3]\n    spots := [point { .x = 2 }]\n";
            for (uint32_t index = 0; index < count; index++)
            {
                char line[96] = {};
                if (kind == 0)
                {
                    snprintf(line, sizeof(line), "    if total > 3 {\n        total += 1\n    } else {\n        total -= 1\n    }\n");
                }
                else
                {
                    snprintf(line, sizeof(line), "    a%u := [%u]\n", index, index);
                }
                strcat(text, line);
            }
            strcat(text, kind == 0 ? "    at := 1\n    items[at] = items[0] + total\n    spots[0] = spots[0]\n    return items[at] + items[0 ..< at].length() + spots[0].x\n}\n"
                                   : "    items.push(total)\n    spots.push(point { .x = total })\n    for value in items {\n        total += value\n    }\n"
                                     "    for spot in spots {\n        total += spot.x\n    }\n    return total\n}\n");
            clean = _sweep(context, text);
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
}
