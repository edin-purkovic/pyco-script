// tests/semantic/strings_module_tests.cpp - 22's `strings` module in the checker (plans/005-data 10 R2, R3): the
// module with no file, reached by a qualified and a selective import; 17's and 02's rules on it (E0202, E1705, E1713,
// E1715, E0201, W1701); each function checked as the script function of its signature (U3: E0505, E0506); a type
// argument's forms (E1401, E1405, E1403, an alias its type, a distinct type refused, U5); a function as a value, a
// call in a constant expression `unsupported`; the parsers' `?T` (10-2).

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void the_strings_module_is_reached_by_its_imports(test::context_t *context)
{
    // R3: `import strings` binds `strings`, whose names are strings.inc's; a selective import binds each name it
    // lists; every rule 17 gives imports holds.
    const program_case_t PROGRAMS[] = {
        _one("qualified", "import strings\n\nmain :: function() string {\n    return strings.to_upper(\"a\") + strings.repeat(\"b\", 2)\n}\n", ""),
        _one("selective", "import strings { join, pad_left }\n\nmain :: function() string {\n    return pad_left(join([\"a\", \"b\"], \",\"), 5, ' ')\n}\n", ""),
        _one("both forms", "import strings\nimport strings { to_lower }\n\nmain :: function() string {\n    return to_lower(\"A\") + strings.to_lower(\"B\")\n}\n", ""),
        _one("a name it lacks", "import strings\n\nmain :: function() string {\n    return strings.reverse(\"a\")\n}\n", "E1713 main.pyco:4 `strings.reverse`\n"),
        _one("a listed name it lacks", "import strings { reverse }\n\nmain :: function() int {\n    return 1\n}\n", "E1705 main.pyco:1 `reverse`\n"),
        _one("the module as a value", "import strings\n\nmain :: function() int {\n    x := strings\n    return 0\n}\n", "E1715 main.pyco:4 `strings`\n  note a module is reached through its exports, as `strings.name`\n"),
        _one("unused", "import strings\n\nmain :: function() int {\n    return 0\n}\n", "W1701 main.pyco:1 `strings`\n"),
        _one("a second import of one form", "import strings\nimport strings\n\nmain :: function() string {\n    return strings.to_upper(\"a\")\n}\n", "E1706 main.pyco:2 `import strings`\n"),
        _one("not imported", "main :: function() string {\n    return strings.to_upper(\"a\")\n}\n", "E0202 main.pyco:2 `strings`\n"),
        // 02's promise: a script's own `join` and `strings.join` side by side; a selective import of a name the file
        // defines is the shadowing ban's E0201.
        _one("its own join beside the module's", "import strings\n\njoin :: function(a string, b string) string {\n    return a + b\n}\n\nmain :: function() string {\n    return join(\"a\", \"b\") + strings.join([\"c\"], \",\")\n}\n", ""),
        _one("a selective name it defines", "import strings { join }\n\njoin :: function(a string, b string) string {\n    return a + b\n}\n\nmain :: function() string {\n    return join(\"a\", \"b\")\n}\n",
             "E0201 main.pyco:3 `join`\n  label main.pyco:1 `join` declared here first\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void the_strings_functions_take_their_signatures(test::context_t *context)
{
    // U3: each argument checked as a script function's parameter of its type, by 05's rules alone: an untyped constant
    // takes its type (a character literal an `int`), an array literal its element, a distinct value its conversion.
    const program_case_t PROGRAMS[] = {
        _one("every function", "import strings\n\nmain :: function() (string, ?string, []uint8) {\n    parts := [\"a\", \"b\"]\n    bytes := strings.to_bytes(\"hi\")\n"
                               "    text := strings.to_upper(strings.to_lower(\"Ab\")) + strings.repeat(\"x\", 3) + strings.join(parts, \", \") + strings.pad_left(\"7\", 3, '0') + strings.pad_right(\"n\", 2, '.')\n"
                               "    return text, strings.from_bytes(bytes), bytes\n}\n",
             ""),
        // 10-2: each parser's `?T` of its type argument, an alias its type (U5), held as any `?T` is.
        _one("the parsers", "import strings\n\ncount :: int\n\nmain :: function() (?int, ?count, ?uint8, ?float32, ?float64) {\n"
                            "    return strings.parse_int[int](\"42\"), strings.parse_int[count](\"-0\"), strings.parse_int[uint8](\"255\"), strings.parse_float[float32](\".5\"), strings.parse_float[float64](\"1e-1\")\n}\n",
             ""),
        _one("a parser's int8 returned as an int", "import strings\n\nmain :: function() int {\n    return strings.parse_int[int8](\"7\") ?? 0\n}\n",
             "E0316 main.pyco:4 `strings.parse_int[int8](\"7\") ?? 0`\n"),
        _one("a number for a parser's text", "import strings\n\nmain :: function() ?int {\n    return strings.parse_int[int](5)\n}\n",
             "E0506 main.pyco:4 `5`\n  note `strings.parse_int[T](text string) ?T, T an integer type`\n"),
        _one("a count of another integer type", "import strings\n\nmain :: function() string {\n    count := int64(2)\n    return strings.repeat(\"a\", count)\n}\n",
             "E0506 main.pyco:5 `count`\n  note `strings.repeat(text string, count int) string`\n"),
        _one("a string for a count", "import strings\n\nmain :: function() string {\n    return strings.repeat(\"a\", \"2\")\n}\n",
             "E0506 main.pyco:4 `\"2\"`\n  note `strings.repeat(text string, count int) string`\n"),
        _one("a string for the parts", "import strings\n\nmain :: function() string {\n    return strings.join(\"a\", \",\")\n}\n",
             "E0506 main.pyco:4 `\"a\"`\n  note `strings.join(parts []string, separator string) string`\n"),
        _one("an array of int for the bytes", "import strings\n\nmain :: function() ?string {\n    bytes := [1, 2]\n    return strings.from_bytes(bytes)\n}\n",
             "E0506 main.pyco:5 `bytes`\n  note `strings.from_bytes(bytes []uint8) ?string`\n"),
        _one("a distinct width", "import strings\n\ncolumns :: distinct int\n\nmain :: function() string {\n    width := columns(3)\n    return strings.pad_left(\"a\", width, ' ')\n}\n",
             "E0506 main.pyco:7 `width`\n  note `strings.pad_left(text string, width int, fill int) string`\n"),
        _one("too few", "import strings\n\nmain :: function() string {\n    return strings.repeat(\"a\")\n}\n",
             "E0505 main.pyco:4 `strings.repeat(\"a\")`\n  note `strings.repeat(text string, count int) string`\n"),
        _one("a marked argument", "import strings\n\nmain :: function() string {\n    text := \"a\"\n    return strings.to_upper(&mutable text)\n}\n",
             "E0509 main.pyco:5 `&mutable`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void the_strings_type_arguments_take_their_forms(test::context_t *context)
{
    // R3 and U5: a missing type argument E1401, two or one on a function of none E1405, one of another kind E1403 (a
    // distinct type among them), an alias its type.
    const program_case_t PROGRAMS[] = {
        _one("no type argument", "import strings\n\nmain :: function() ?int {\n    return strings.parse_int(\"1\")\n}\n",
             "E1401 main.pyco:4 `strings.parse_int`\n"),
        _one("no type argument, selectively", "import strings { parse_float }\n\nmain :: function() ?float {\n    return parse_float(\"1\")\n}\n",
             "E1401 main.pyco:4 `parse_float`\n"),
        _one("two type arguments", "import strings\n\nmain :: function() ?int {\n    return strings.parse_int[int, int](\"1\")\n}\n", "E1405 main.pyco:4 `[int, int]`\n"),
        _one("a type argument on a function of none", "import strings\n\nmain :: function() string {\n    return strings.join[string]([\"a\"], \",\")\n}\n", "E1405 main.pyco:4 `[string]`\n"),
        _one("a float for parse_int", "import strings\n\nmain :: function() ?float {\n    return strings.parse_int[float](\"1\")\n}\n",
             "E1403 main.pyco:4 `float`\n  note `parse_int` reads an integer type, `int8` to `uint64` or `int`; a distinct type's value is its base's converted, `meters(strings.parse_int[int](text) ?? 0)`\n"),
        _one("an int for parse_float", "import strings\n\nmain :: function() ?int {\n    return strings.parse_float[int](\"1\")\n}\n",
             "E1403 main.pyco:4 `int`\n  note `parse_float` reads `float32` or `float64`, or `float`; a distinct type's value is its base's converted\n"),
        _one("a bool", "import strings\n\nmain :: function() ?bool {\n    return strings.parse_int[bool](\"1\")\n}\n",
             "E1403 main.pyco:4 `bool`\n  note `parse_int` reads an integer type, `int8` to `uint64` or `int`; a distinct type's value is its base's converted, `meters(strings.parse_int[int](text) ?? 0)`\n"),
        _one("a distinct type", "import strings\n\nmeters :: distinct int\n\nmain :: function() ?meters {\n    return strings.parse_int[meters](\"1\")\n}\n",
             "E1403 main.pyco:6 `meters`\n  note `parse_int` reads an integer type, `int8` to `uint64` or `int`; a distinct type's value is its base's converted, `meters(strings.parse_int[int](text) ?? 0)`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void strings_values_end_unsupported(test::context_t *context)
{
    // A call in a field's default (18, V15, 04-2's place), a parser's included, ends the compilation `unsupported`, as
    // `math`'s does, a module constant's running since 006/04-1; a `strings` function is a value since 006/01 (R18,
    // its cases in function_value_tests.cpp).
    struct case_t
    {
        const char *text;
        const char *feature;
    };
    const case_t CASES[] = {
        {"import strings\n\nline :: struct { wide string = strings.repeat(\"a\", 2) }\n\nmain :: function() string {\n    return line{}.wide\n}\n", "compile_time_calls"},
        {"import strings\n\nline :: struct { limit int = strings.parse_int[int](\"42\") ?? 0 }\n\nmain :: function() int {\n    return line{}.limit\n}\n", "compile_time_calls"},
    };
    for (const case_t &one : CASES)
    {
        const program_file_t files[] = {{"main.pyco", one.text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        bool right = compiled.model.status == semantic::status_t::unsupported && same_text(semantic::feature_name(compiled.model.feature), one.feature);
        if (!right)
        {
            printf("    `%s` ends %s, not unsupported %s\n", one.text, compiled.model.status == semantic::status_t::unsupported ? semantic::feature_name(compiled.model.feature).data : "otherwise", one.feature);
            test::fail_at(context, __FILE__, __LINE__, one.text);
        }
        destroy_program(&compiled);
    }
}
