#pragma once
// tests/ir/constant_forms.h - programs that read constants past the inline bytes (plans/006-abstraction 05 R16), each
// form of a table whose element, key or value is a node of its own and of a value held whole for a read where it
// stands, by an index known only as it runs, or by `&`: run on the IR (constant_tests.cpp) and on bytecode
// (codegen/constant_tests.cpp).

#include <stdint.h>

namespace constant_forms
{
    // What stands before each form's text. `row` is 1,204 bytes, and `unit`'s default is not zero, so `[300]unit{}` is
    // one value 300 times.
    inline constexpr const char *ROWS = "row :: struct {\n    cells [300]int,\n    n int,\n}\n\nunit :: struct {\n    x int = 7,\n}\n\n"
                                        "made :: function(n int) row {\n    built := row{}\n    for at in 0 ..< 300 {\n        built.cells[at] = n * at\n    }\n    built.n = n\n    return built\n}\n\n";

    // The bytes the program holds whole are the form's own: 1,204 an element of `row`, 1,200 of `[300]unit`, whichever
    // nodes two elements share. `constants` counts the struct constants among them, `made` the instructions of `main`
    // that make a value all the same, a local's fill.
    struct form_t
    {
        const char *name;
        const char *text;
        const char *expected;
        uint64_t bytes;
        uint32_t constants;
        uint32_t made = 0;
    };
    inline constexpr form_t FORMS[] = {
        {"two elements that differ and one of zeros",
         "TABLE :: [made(1), made(2), row{}]\n\nmain :: function() (int, int, int, int) {\n    sum := 0\n    for at in 0 ..< TABLE.length() {\n        sum += TABLE[at].cells[at + 10] + TABLE[at].n\n    }\n    last := 2\n"
         "    return sum, TABLE[last - 1].cells[299], TABLE[last].cells[last], TABLE.length()\n}\n",
         "returned 35, 598, 0, 3", 3612, 0},
        {"one element twice", "TABLE :: [made(2), made(2)]\n\nmain :: function() (int, int) {\n    at := 1\n    return TABLE[at].cells[at + 2], TABLE[at - 1].cells[at]\n}\n", "returned 6, 2", 2408, 0},
        {"an element copied and changed",
         "TABLE :: [made(1), made(2)]\n\nmain :: function() (int, int, int) {\n    at := 1\n    kept := TABLE[at]\n    kept.cells[3] = 100\n    return kept.cells[3], TABLE[at].cells[3], kept.cells[4]\n}\n",
         "returned 100, 6, 8", 2408, 0},
        {"elements whose own fields are nodes",
         "pair :: struct {\n    first row,\n    second row,\n    tag int,\n}\n\nTABLE :: [pair { .first = made(1), .second = made(3), .tag = 5 }, pair { .first = made(3), .second = row{}, .tag = 6 }]\n\n"
         "main :: function() (int, int, int) {\n    sum := 0\n    for at in 0 ..< 2 {\n        sum += TABLE[at].second.cells[7] + TABLE[at].tag\n    }\n    at := 1\n    kept := TABLE[at]\n    return sum, TABLE[at].first.cells[4], kept.first.n + kept.second.n\n}\n",
         "returned 32, 12, 3", 4824, 0},
        {"an element repeated inside a repeated one",
         "changed :: function() [40][300]unit {\n    built := [40][300]unit{}\n    built[3][4].x = 9\n    return built\n}\n\nTABLE :: [[40][300]unit{}, changed(), [40][300]unit{}]\n\n"
         "main :: function() (int, int, int) {\n    sum := 0\n    for at in 0 ..< 3 {\n        sum += TABLE[at][at + 2][at + 3].x\n    }\n    at := 1\n    return sum, TABLE[at][39][299].x, TABLE[at + 1][0][at].x\n}\n",
         "returned 23, 7, 7", 144000, 0},
        {"an array inside such an array",
         "holder :: struct {\n    cells [300]int,\n    rows []row,\n}\n\nTABLE :: [holder { .rows = [made(1), made(4)] }, holder{}]\n\n"
         "main :: function() (int, int, int) {\n    at := 1\n    return TABLE[at - 1].rows[at].cells[7], TABLE[at].rows.length(), TABLE[at - 1].rows.length()\n}\n",
         "returned 28, 0, 2", 4824, 0},
        {"a map's values",
         "TABLE :: [\"a\": made(1), \"b\": made(2)]\n\nmain :: function() (int, int, int) {\n    sum := 0\n    for key, &value in TABLE {\n        sum += value.n * key.length()\n    }\n    key := \"b\"\n    return sum, (TABLE[key] ?? row{}).cells[9], (TABLE[\"z\"] ?? made(3)).cells[1]\n}\n",
         "returned 3, 18, 3", 2424, 0},
// A key holds no array, so it is wide by its fields: 1,028 bytes.
        {"a map's keys",
         "four :: struct {\n    a int,\n    b int,\n    c int,\n    d int,\n}\n\nsixteen :: struct {\n    a four,\n    b four,\n    c four,\n    d four,\n}\n\nmany :: struct {\n    a sixteen,\n    b sixteen,\n    c sixteen,\n    d sixteen,\n}\n\nwide :: struct {\n    a many,\n    b many,\n    c many,\n    d many,\n    n int,\n}\n\nkeyed :: function(n int) wide {\n    built := wide{}\n    built.n = n\n    return built\n}\n\n"
         "TABLE :: [keyed(1): 5, keyed(2): 6]\n\nmain :: function() (int, int) {\n    n := 2\n    return TABLE[keyed(n)] ?? 0, TABLE[keyed(n + 1)] ?? 0\n}\n",
         "returned 6, 0", 2072, 0},
        {"an enum's payload",
         "choice :: enum {\n    empty,\n    some(at row),\n}\n\nTABLE :: [choice.some(made(2)), choice.empty]\n\nof :: function(at int) int {\n    return match TABLE[at] {\n        .some(kept) => kept.cells[5]\n        .empty => -1\n    }\n}\n\n"
         "main :: function() (int, int) {\n    return of(0), of(1)\n}\n",
         "returned 10, -1", 2416, 0},
        {"one value repeated", "TABLE :: [300]unit{}\n\nmain :: function() int {\n    at := 299\n    return TABLE[at].x\n}\n", "returned 7", 1200, 1},
        {"one scalar repeated",
         "sevens :: function() [300]int {\n    built := [300]int{}\n    for at in 0 ..< 300 {\n        built[at] = 7\n    }\n    return built\n}\n\nTABLE :: sevens()\n\nmain :: function() int {\n    at := 299\n    return TABLE[at] + TABLE[at - 299]\n}\n",
         "returned 14", 1200, 1},
        {"a repeated value of repeated ones", "TABLE :: [40][300]unit{}\n\nmain :: function() int {\n    at := 39\n    return TABLE[at][at + 200].x\n}\n", "returned 7", 48000, 1},
        {"a struct that holds a repeated one",
         "state :: struct {\n    units [300]unit,\n    n int = 3,\n}\n\nSTATE :: state{}\n\nof :: function(&held state, at int) int {\n    return held.units[at].x + held.n\n}\n\n"
         "main :: function() int {\n    return of(STATE, 100)\n}\n",
         "returned 10", 1204, 1},
        {"structs that hold strings",
         "named :: struct {\n    name string,\n    cells [300]int,\n}\n\nname_of :: function(n int) named {\n    built := named { .name = \"n{n}\" }\n    built.cells[n] = n\n    return built\n}\n\n"
         "names :: function() [3]named {\n    return [name_of(1), name_of(20), name_of(299)]\n}\n\nTABLE :: names()\n\n"
         "main :: function() (int, int, int) {\n    at := 1\n    return TABLE[at].name.length(), TABLE[at + 1].cells[299], TABLE[at - 1].name.length()\n}\n",
         "returned 3, 299, 2", 3624, 1},
        {"all zeros", "TABLE :: [300]int{}\n\nmain :: function() int {\n    at := 299\n    return TABLE[at] + 1\n}\n", "returned 1", 1200, 1},
        {"every element apart, which holds itself",
         "TABLE :: made(5)\n\nmain :: function() int {\n    at := 299\n    return TABLE.cells[at]\n}\n", "returned 1495", 0, 0},
        // A part past the inline bytes that takes bytes and has no scalar (AQ653): no reference names it, and the
        // block's node holds a run of zeros there, so such a constant is held whole beside its node: `HELD`, and the
        // literal it is compared with, each a value of its own. An enum's node holds a run for what its union leaves
        // past its own case's payload, past 1,024 bytes of them.
        {"a part of no scalar before one",
         "holder :: struct {\n    cells [2000][0]int,\n    n int = 4,\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].n, grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 4008, 2, 1},
        {"a part of no scalar after one",
         "holder :: struct {\n    n int = 4,\n    cells [2000][0]int,\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].n, grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 4008, 2, 1},
        {"a part of no scalar between two",
         "holder :: struct {\n    n int = 4,\n    cells [2000][0]int,\n    last int = 3,\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].n, grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 4016, 2, 1},
        {"two parts of no scalar",
         "holder :: struct {\n    cells [2000][0]int,\n    n int = 4,\n    more [2000][0]int,\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].n, grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 8008, 2, 1},
        {"a part of no scalar two levels deep",
         "holder :: struct {\n    cells [2][1000][0]int,\n    n int = 4,\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].n, grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 4008, 2, 1},
        {"a struct of no scalar",
         "blank :: struct {\n    cells [2000][0]int,\n}\n\nholder :: struct {\n    blank blank,\n    n int = 4,\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].n, grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 4008, 2, 1},
        {"elements of an empty struct",
         "empty :: struct {}\n\nholder :: struct {\n    cells [2000]empty,\n    n int = 4,\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].n, grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 4008, 2, 1},
        {"a part of no string beside one",
         "holder :: struct {\n    cells [2000][0]string,\n    name string = \"abcd\",\n}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.name.length()\n}\n\n"
         "main :: function() (int, int, bool) {\n    grid := [3]holder{}\n    sum := 0\n    for item in grid {\n        sum += of(item)\n    }\n    at := 2\n    return of(HELD), sum + grid[at].name.length(), grid[at] == holder{}\n}\n",
         "returned 4, 16, true", 4016, 2, 1},
        {"another case of no scalar",
         "choice :: enum {\n    one(n int),\n    other(cells [2000][0]int),\n}\n\nHELD :: choice.one(4)\n\nGRID :: [HELD, choice.one(4)]\n\nof :: function(&held choice) int {\n    return match held {\n        .one(n) => n\n        .other(_) => 90\n    }\n}\n\n"
         "main :: function() (int, int, bool) {\n    sum := 0\n    for item in GRID {\n        sum += of(item)\n    }\n    at := 1\n    return of(HELD), sum + of(GRID[at]), GRID[at] == HELD\n}\n",
         "returned 4, 12, true", 6012, 1},
        {"its own case of no scalar",
         "choice :: enum {\n    one(n int),\n    other(cells [2000][0]int),\n}\n\nHELD :: choice.other([2000][0]int{})\n\nGRID :: [HELD, choice.other([2000][0]int{})]\n\nof :: function(&held choice) int {\n    return match held {\n        .one(_) => 90\n        .other(cells) => cells.length()\n    }\n}\n\n"
         "main :: function() (int, int, bool) {\n    sum := 0\n    for item in GRID {\n        sum += of(item)\n    }\n    at := 1\n    return of(HELD), sum + of(GRID[at]), GRID[at] == HELD\n}\n",
         "returned 2000, 6000, true", 6012, 1},
        {"another case that leaves 1,024 bytes past its own",
         "filled :: function() [22]int64 {\n    built := [22]int64{}\n    built[3] = 4\n    return built\n}\n\nchoice :: enum {\n    some(cells [22]int64),\n    other(cells [150]int64),\n}\n\nHELD :: choice.some(filled())\n\nGRID :: [HELD, choice.some(filled())]\n\nof :: function(&held choice) int {\n    return match held {\n        .some(cells) => int(cells[3])\n        .other(_) => 90\n    }\n}\n\n"
         "main :: function() (int, int, bool) {\n    sum := 0\n    for item in GRID {\n        sum += of(item)\n    }\n    at := 1\n    return of(HELD), sum + of(GRID[at]), GRID[at] == HELD\n}\n",
         "returned 4, 12, true", 2416, 0},
        {"another case that leaves 1,032 bytes past its own",
         "filled :: function() [21]int64 {\n    built := [21]int64{}\n    built[3] = 4\n    return built\n}\n\nchoice :: enum {\n    some(cells [21]int64),\n    other(cells [150]int64),\n}\n\nHELD :: choice.some(filled())\n\nGRID :: [HELD, choice.some(filled())]\n\nof :: function(&held choice) int {\n    return match held {\n        .some(cells) => int(cells[3])\n        .other(_) => 90\n    }\n}\n\n"
         "main :: function() (int, int, bool) {\n    sum := 0\n    for item in GRID {\n        sum += of(item)\n    }\n    at := 1\n    return of(HELD), sum + of(GRID[at]), GRID[at] == HELD\n}\n",
         "returned 4, 12, true", 3624, 1},
        {"an optional's value of no scalar",
         "maybe :: function(there bool) ?[2000][0]int {\n    return if there then [2000][0]int{} else none\n}\n\nHELD :: maybe(true)\n\nof :: function(&held ?[2000][0]int) int {\n    return if held == none then 90 else 4\n}\n\n"
         "main :: function() (int, int) {\n    return of(HELD), of(maybe(false))\n}\n",
         "returned 4, 90", 4002, 2},
        {"a fixed array of no element, whose element is past them",
         "HELD :: [0]row{}\n\nof :: function(&held [0]row) int {\n    return held.length()\n}\n\n"
         "main :: function() int {\n    return of(HELD)\n}\n",
         "returned 0", 0, 0},
    };
} // namespace constant_forms
