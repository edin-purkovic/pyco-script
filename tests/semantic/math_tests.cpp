// tests/semantic/math_tests.cpp - 21's `math` module in the checker (plans/005-data 09 Q1, Q2, R11 to R14): the module
// with no file, reached by a qualified and a selective import, its constants untyped; 17's and 02's rules on it (E0202,
// E1705, E1713, E1715, E0201, W1701, W1702); the closed table of shapes (R11), an untyped constant taking `float`
// (R12), a distinct type refused (R13), a constant zero divisor E0306 (R14); a later half's function `unsupported`.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void the_math_module_is_reached_by_its_imports(test::context_t *context)
{
    // Q1: `import math` binds `math`, whose names are math.inc's; a selective import binds each name it lists; the
    // constants are untyped, so a constant expression may use them (18).
    const program_case_t PROGRAMS[] = {
        _one("qualified", "import math\n\nmain :: function() float {\n    return math.sqrt(2.0) + math.floor(math.PI)\n}\n", ""),
        _one("selective", "import math { sqrt, PI }\n\nmain :: function() float {\n    return sqrt(PI)\n}\n", ""),
        _one("both forms", "import math\nimport math { dot }\n\nmain :: function() float {\n    v := vec3(1.0)\n    return dot(v, v) + math.length(v)\n}\n", ""),
        _one("a constant of PI", "import math\n\nHALF :: math.PI / 2.0\n\nmain :: function() float64 {\n    return HALF\n}\n", ""),
        _one("a name it lacks", "import math\n\nmain :: function() float {\n    return math.square(2.0)\n}\n", "E1713 main.pyco:4 `math.square`\n"),
        _one("a listed name it lacks", "import math { square }\n\nmain :: function() float {\n    return 1.0\n}\n", "E1705 main.pyco:1 `square`\n"),
        _one("the module as a value", "import math\n\nmain :: function() int {\n    x := math\n    return 0\n}\n", "E1715 main.pyco:4 `math`\n  note a module is reached through its exports, as `math.name`\n"),
        _one("unused", "import math\n\nmain :: function() int {\n    return 0\n}\n", "W1701 main.pyco:1 `math`\n"),
        _one("a listed name unused", "import math { sqrt, floor }\n\nmain :: function() float {\n    return sqrt(4.0)\n}\n", "W1702 main.pyco:1 `floor`\n"),
        // 02's promise: a script's own `sqrt` and `math.sqrt` side by side; a selective import of a name the file
        // defines is the shadowing ban's E0201.
        _one("its own sqrt beside math's", "import math\n\nsqrt :: function(x float) float {\n    return x\n}\n\nmain :: function() float {\n    return sqrt(2.0) + math.sqrt(4.0)\n}\n", ""),
        _one("a selective name it defines", "import math { sqrt }\n\nsqrt :: function(x float) float {\n    return x\n}\n\nmain :: function() float {\n    return sqrt(2.0)\n}\n",
             "E0201 main.pyco:3 `sqrt`\n  label main.pyco:1 `sqrt` declared here first\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // 17's example: `math` imported in main.pyco and not in helpers.pyco is E0202 there.
    const program_case_t FILES[] = {
        {.name = "another file's import", .files = {{"main.pyco", "import helpers\nimport math\n\nmain :: function() float {\n    return helpers.root(math.sqrt(256.0))\n}\n"},
                                                    {"helpers.pyco", "export root :: function(value float) float {\n    return math.sqrt(value)\n}\n"}},
         .count = 2,
         .listing = "E0202 helpers.pyco:2 `math`\n"},
    };
    run_programs(context, FILES, PYCO_SCRIPT_COUNT_OF(FILES), "main", __FILE__, __LINE__);
}

void the_math_functions_take_their_shapes(test::context_t *context)
{
    // R11: the closed table, each argument fitting the shapes the ones before it left; U3's scalar forms alone; R12's
    // untyped constants taking `float`; R13's distinct values converted; R14's constant zero divisor.
    const program_case_t PROGRAMS[] = {
        _one("the forms", "import math\n\nmain :: function() float {\n    v := vec3(1.0, 2.0, 3.0)\n    q := quat{}\n    a := math.mix(v, v, 0.5) + math.mod(v, 2.0) + math.step(1.0, v) + math.smoothstep(0.0, 1.0, v) + math.cross(v, v)\n"
                            "    b := math.normalize(q)\n    c := math.mix(q, q, 0.5)\n    d := float64(2.0)\n    e := math.sqrt(d) + math.floor(d) + math.mod(d, 3.0)\n    return a.x + b.w + c.w + float(e) + math.dot(q, q) + math.distance(v, v) + math.radians(1.0) + math.degrees(1.0)\n}\n",
             ""),
        _one("untyped constants take float", "import math\n\nmain :: function() float {\n    return math.sqrt(2) + math.mix(1, 2, 0.5) + math.mod(7, 2)\n}\n", ""),
        _one("an integer constant no float holds", "import math\n\nmain :: function() float {\n    return math.sqrt(16777217)\n}\n", "E0304 main.pyco:4 `16777217`\n"),
        _one("an int variable", "import math\n\nmain :: function() float {\n    count := 4\n    return math.sqrt(count)\n}\n", "E0506 main.pyco:5 `count`\n  note `math.sqrt` takes a float or a float vector\n"),
        _one("two float types", "import math\n\nmain :: function() float64 {\n    a := float64(1.0)\n    b := float(2.0)\n    return math.mod(a, b)\n}\n",
             "E0506 main.pyco:6 `b`\n  note `math.mod` takes two floats of one type, two vectors of one type, or a vector and a `float`\n"),
        _one("a scalar where no shape takes one", "import math\n\nmain :: function() vec3 {\n    v := vec3(1.0)\n    return math.mix(0.5, v, v)\n}\n",
             "E0506 main.pyco:5 `v`\n  note `math.mix` takes three floats of one type, three vectors of one type, two vectors and a `float`, or two `quat`s and a `float`\n"),
        _one("a quat's mix by a quat", "import math\n\nmain :: function() quat {\n    q := quat{}\n    return math.mix(q, q, q)\n}\n",
             "E0506 main.pyco:5 `q`\n  note `math.mix` takes three floats of one type, three vectors of one type, two vectors and a `float`, or two `quat`s and a `float`\n"),
        _one("an integer vector", "import math\n\nmain :: function() int {\n    c := ivec3(1, 2, 3)\n    return int(math.dot(c, c))\n}\n", "E0506 main.pyco:5 `c`\n  note `math.dot` takes two vectors of one type, or two `quat`s\n"),
        _one("a vector's atan2 by a scalar", "import math\n\nmain :: function() vec2 {\n    v := vec2(1.0)\n    return math.atan2(v, 1.0)\n}\n",
             "E0506 main.pyco:5 `1.0`\n  note `math.atan2` takes two floats of one type, or two vectors of one type\n"),
        _one("a distinct value", "import math\n\nposition :: distinct vec3\n\nmain :: function() vec3 {\n    p := position(1.0)\n    return math.normalize(p)\n}\n",
             "E0506 main.pyco:7 `p`\n  note a library function takes a distinct value converted to its base first, `vec3(p)`\n"),
        _one("too few", "import math\n\nmain :: function() float {\n    return math.mix(1.0, 2.0)\n}\n", "E0505 main.pyco:4 `math.mix(1.0, 2.0)`\n"),
        _one("the integers", "import math\n\nmain :: function() int {\n    small := int8(-7)\n    return math.div_floor(-7, 2) + int(math.mod_euclid(small, int8(2)))\n}\n", ""),
        _one("a constant zero divisor", "import math\n\nmain :: function() int {\n    return math.div_floor(5, 0)\n}\n", "E0306 main.pyco:4 `0`\n"),
        _one("a float for an integer function", "import math\n\nmain :: function() int {\n    return math.mod_floor(5.0, 2)\n}\n", "E0506 main.pyco:4 `5.0`\n  note `math.mod_floor` takes two values of one integer type\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void later_math_functions_and_values_end_unsupported(test::context_t *context)
{
    // A later half's function (09-3's float64 transcendentals, 09-4's matrices), `math.sqrt` used as a value (12,
    // M4b) and a `math` call in a constant expression (18, V15) each end the compilation `unsupported`.
    struct case_t
    {
        const char *text;
        const char *feature;
    };
    const case_t CASES[] = {
        {"import math\n\nmain :: function() float64 {\n    return math.sin(float64(1.0))\n}\n", "math_module"},
        {"import math\n\nmain :: function() float {\n    return math.determinant(mat3{})\n}\n", "math_module"},
        {"import math\n\nmain :: function() float {\n    root := math.sqrt\n    return 0.0\n}\n", "function_values"},
        {"import math\n\nROOT :: math.sqrt(2.0)\n\nmain :: function() float {\n    return ROOT\n}\n", "compile_time_calls"},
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
        }
        PYCO_SCRIPT_CHECK(context, right);
        destroy_program(&compiled);
    }
}
