#!/usr/bin/env python3
"""tests/c/names.py: holds the C header to the C++ one (plans/007-boundary 08).

    python3 -I tests/c/names.py <pyco_script.h> <pyco_script_c.h> <version.txt> [--nm=<nm> --library=<archive> --host=<object>]
    python3 -I tests/c/names.py <pyco_script.h> <pyco_script_c.h> <version.txt> --self-test

- **Every plain function of pyco_script.h has its C function,** or stands in LEFT_OUT with the reason, and the C header
  has no other but `pyco_script_c_version`. An overload's C name is OVERLOADS' below: what it is of, after its own name.
- **Every struct, enum and constant of the plain functions' has its C one,** with the same members or values in the same
  order. That each lies at the same place, and is of the same value, is what src/api/c_header.cpp doesn't compile without.
- **Every C function is defined by the library and asked for by the host in C,** tests/c/host.c, by their symbols.
- **The version:** version.txt has a line for each number that PYCO_SCRIPT_C_VERSION has had, with the digest of the
  header's declarations then, its comments left out. The last line is the header's. Until something of Pyco Script is
  released the number may stay and its digest be written anew; from the first release on a change of the digest needs a
  number of its own, and a line under the others.

It prints what is wrong, a line for each, and ends 1; `--self-test` plants a fault of each kind and ends 1 unless every
one is told, and nothing is wrong without them."""
import hashlib
import re
import subprocess
import sys

# What every name of the C header begins with, a constant's in capitals.
PREFIX = "pyco_script_"
CONSTANT = PREFIX.upper()

# The C name of each function that C++ tells apart by its parameters: by its name and what its first, and where that is
# not enough its second or a later one, is.
OVERLOADS = {
    ("initialize", "arena_t"): "initialize_arena",
    ("initialize", "program_t"): "initialize_value",
    ("destroy", "host_t"): "destroy_host",
    ("destroy", "compiler_t"): "destroy_compiler",
    ("destroy", "program_t"): "destroy_program",
    ("destroy", "context_t"): "destroy_context",
    ("destroy", "context_t", "program_t"): "destroy_value",
    ("type_of", "host_t"): "type_of_host",
    ("type_of", "program_t"): "type_of_program",
    ("find", "program_t", "char"): "find",
    ("find", "program_t", "entry_row_t"): "find_row",
    ("find", "program_t", "declaration_t", "char"): "find_declared",
    ("find", "program_t", "declaration_t", "entry_row_t"): "find_declared_row",
    ("make_text", "context_t"): "make_text",
    ("make_text", "host_call_t"): "call_make_text",
    ("make_array", "context_t"): "make_array",
    ("make_array", "host_call_t"): "call_make_array",
    ("insert_entry", "context_t"): "insert_entry",
    ("insert_entry", "host_call_t"): "call_insert_entry",
    ("assign", "context_t", "program_t"): "assign_value",
    ("assign", "context_t", "string_t"): "assign_text",
    ("member_at", "program_t", "declaration_t"): "member_at_of_declaration",
    ("member_at", "program_t", "member_t"): "member_at_of_member",
    ("annotation_count", "program_t", "declaration_t"): "annotation_count_of_declaration",
    ("annotation_count", "program_t", "member_t"): "annotation_count_of_member",
    ("annotation_at", "program_t", "declaration_t"): "annotation_at_of_declaration",
    ("annotation_at", "program_t", "member_t"): "annotation_at_of_member",
    ("annotation_named", "program_t", "declaration_t"): "annotation_named_of_declaration",
    ("annotation_named", "program_t", "member_t"): "annotation_named_of_member",
    # One function in C++, but of an arena, which its name alone doesn't say without its type beside it.
    ("reset", "arena_t"): "reset_arena",
}

# What C++'s own types make of a plain form, and the structs those lines take: C fills in the plain form itself.
LEFT_OUT = {
    ("add_annotation", "host_t", "char"): "a line of the typed layer over the one that takes a row",
    ("add_constant", "module_t", "char"): "a line of the typed layer over the one that takes a row",
    ("assign", "context_t", "owned_t"): "a line of the typed layer over the one that takes a string_t",
    "annotation_options_t": "the typed layer's",
    "function_options_t": "the typed layer's",
    "property_options_t": "the typed layer's",
    "layout_check_t": "the typed layer's",
}

ONLY_IN_C = {"c_version"}


def bare(text):
    """A header without its comments and its preprocessor's lines."""
    text = re.sub(r"//[^\n]*", "", text)
    return re.sub(r"^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", "", text, flags=re.M)


def statements(text):
    """What a C++ header declares at its namespace's own level: each declaration or definition, whole, on one line."""
    begin = text.index("{", text.index("namespace pyco_script")) + 1
    made, depth = [], 0
    for at in range(begin, len(text)):
        letter = text[at]
        if letter == "{":
            depth += 1
        elif letter == "}":
            depth -= 1
            if depth < 0:
                break
        ends = depth == 0 and (letter == ";" or (letter == "}" and not re.match(r"\s*[;,)]", text[at + 1 :])))
        if ends:
            made.append(" ".join(text[begin : at + 1].split()))
            begin = at + 1
    return made


def members(body):
    """The names of a struct's or a union's members, in order: `float x, y;` is two, `T *(*called)(U *);` one."""
    made = []
    for part in body.split(";"):
        part = part.split("=")[0].strip()
        if "(*" in part:
            made.append(re.search(r"\(\*(\w+)\)", part)[1])
        elif part:
            made += [re.sub(r"\[.*", "", name).split()[-1].lstrip("*&") for name in part.split(",")]
    return made


def values(body):
    return [value.split("=")[0].strip() for value in body.split(",") if value.strip()]


def read_cpp(text):
    """The plain functions, each as (name, what each parameter is of), the structs, the enums and the constants."""
    functions, structs, enums, constants = [], {}, {}, []
    for line in statements(bare(text)):
        if line.startswith(("template", "namespace")):
            continue
        if found := re.match(r"(?:struct|union) (\w+) \{(.*)\}", line):
            structs[found[1]] = members(found[2])
        elif found := re.match(r"enum class (\w+) : uint32_t \{(.*)\}", line):
            enums[found[1]] = values(found[2])
        elif found := re.match(r"constexpr uint32_t (\w+) = ", line):
            constants.append(found[1])
        elif (found := re.match(r"(?:\[\[nodiscard\]\] )?(?:inline )?[\w<> ]*?[ *&]+(\w+)\((.*?)\)(?: ?[;{]|$)", line)) and "=" not in line.split("(")[0]:
            given = re.sub(r"= ?\w*(?:\{\})?", "", found[2])
            functions.append((found[1], *[re.sub(r"^const ", "", part.strip()).split("<")[0].split()[0].rstrip("*&") for part in given.split(",") if part.strip()]))
    return functions, structs, enums, constants


def read_c(text):
    text = bare(text)
    functions = re.findall(rf"^    [\w ]+?[ *]+{PREFIX}(\w+)\([^;{{}}]*\);", text, re.M)
    structs = {found[1]: members(found[2]) for found in re.finditer(rf"(?:struct|union) {CONSTANT}MAY_ALIAS {PREFIX}(\w+)\s*\{{(.*?)\n    \}}", text, re.S)}
    enums = {found[1]: values(found[2]) for found in re.finditer(rf"typedef uint32_t {PREFIX}(\w+);\s*enum\s*\{{(.*?)\}}", text, re.S)}
    return functions, structs, enums


def c_name(function, wanted):
    """The C name of a function of C++'s, by the longest key of `wanted` that it begins with; its own where none does."""
    for length in range(len(function), 1, -1):
        if function[:length] in wanted:
            return wanted[function[:length]]
    return None


def digest(text):
    kept = re.sub(r"//[^\n]*", "", text)
    kept = re.sub(rf"^[ \t]*#define {CONSTANT}C_VERSION[^\n]*", "", kept, flags=re.M)
    return hashlib.sha256(" ".join(kept.split()).encode()).hexdigest()[:32]


def held(cpp, c, version):
    """What is wrong between the two headers and the version's file, a line for each."""
    wrong = []
    functions, structs, enums, constants = read_cpp(cpp)
    c_functions, c_structs, c_enums = read_c(c)
    if len(functions) < 100 or len(structs) < 50 or len(enums) < 12:
        wrong.append(f"pyco_script.h was read as {len(functions)} functions, {len(structs)} structs and {len(enums)} enums: it is written in another way than this script reads")
    names = {}
    for function in functions:
        if c_name(function, LEFT_OUT):
            continue
        overloaded = sum(other[0] == function[0] and not c_name(other, LEFT_OUT) for other in functions) > 1
        name = c_name(function, OVERLOADS)
        if overloaded and name is None:
            wrong.append(f"{function[0]}({', '.join(function[1:])}) is one of several of its name, and has no C name in OVERLOADS")
            continue
        name = name or function[0]
        if name in names:
            wrong.append(f"{name} is the C name of two: {names[name]} and {function}")
        names[name] = function
        if name not in c_functions:
            wrong.append(f"{function[0]}({', '.join(function[1:])}) has no {PREFIX}{name}")
    wrong += [f"{PREFIX}{name} is no function of pyco_script.h's" for name in c_functions if name not in names and name not in ONLY_IN_C]
    for name, inside in structs.items():
        if name in LEFT_OUT:
            continue
        if name not in c_structs:
            wrong.append(f"the struct {name} has no {PREFIX}{name}")
        elif c_structs[name] != inside:
            wrong.append(f"the struct {name} has the members {', '.join(inside)}, and {PREFIX}{name} {', '.join(c_structs[name])}")
    wrong += [f"{PREFIX}{name} is no struct of pyco_script.h's" for name in c_structs if name not in structs]
    for name, inside in enums.items():
        expected = [f"{PREFIX}{name[:-2]}_{value}".upper() for value in inside]
        if c_enums.get(name) != expected:
            wrong.append(f"the enum {name} has the values {', '.join(expected)}, and {PREFIX}{name} {', '.join(c_enums.get(name, ['none']))}")
    wrong += [f"{PREFIX}{name} is no enum of pyco_script.h's" for name in c_enums if name not in enums]
    wrong += [f"the constant {name} has no {CONSTANT}{name}" for name in constants if not re.search(rf"\b{CONSTANT}{name}\b", c)]
    lines = [line.split() for line in version.split("\n") if line.strip() and not line.startswith("#")]
    number = re.search(rf"^#define {CONSTANT}C_VERSION (\d+)$", c, re.M)
    if not number or not lines or lines[-1] != [number[1], digest(c)] or [int(line[0]) for line in lines] != list(range(1, len(lines) + 1)):
        wrong.append(f"version.txt ends with {' '.join(lines[-1]) if lines else 'nothing'}, and the header is version {number[1] if number else 'none'} with the digest {digest(c)}: read version.txt's rule before either is changed")
    return wrong


def asked(c, nm, library, host):
    """The C functions that the library doesn't define, that it defines and the header doesn't have, or that the host never asks for."""
    functions = {PREFIX + name for name in read_c(c)[0]}

    def symbols(path, kinds):
        listed = subprocess.run([nm, "-g", path], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=True).stdout.decode()
        return {found[1] for found in re.finditer(rf"^[0-9a-fA-F ]*[{kinds}] _?({PREFIX}\w+)$", listed, re.M)}

    given, wants = symbols(library, "TtWw"), symbols(host, "U")
    wrong = [f"{name} is declared, and the library doesn't define it" for name in sorted(functions - given)]
    wrong += [f"{name} is defined by the library, and no function of the header" for name in sorted(given - functions)]
    return wrong + [f"{name} is called nowhere in host.c" for name in sorted(functions - wants)]


def self_test(cpp, c, version):
    """A fault of each kind planted, each told by the words beside it."""
    planted = [
        (cpp, c.replace("    void pyco_script_interrupt(pyco_script_context_t *context);\n", ""), "interrupt(context_t) has no pyco_script_interrupt"),
        (cpp.replace("    void interrupt(context_t *context);\n", ""), c, "pyco_script_interrupt is no function of pyco_script.h's"),
        (cpp.replace("    void interrupt(context_t *context);\n", "    void interrupt(context_t *context);\n    void interrupt(host_t *host);\n"), c, "interrupt(host_t) is one of several of its name"),
        (cpp.replace("        uint32_t alignment;\n    };\n    // What a value of the type takes", "        uint32_t alignment;\n        uint32_t more;\n    };\n    // What a value of the type takes"), c, "the struct layout_t has the members size, alignment, more"),
        (cpp, c.replace("        bool in_place;", "        bool placed;"), "and pyco_script_parameter_row_t name, type, mode, placed"),
        (cpp, c.replace("        PYCO_SCRIPT_EFFECT_READS,", "", 1), "the enum effect_t has the values"),
        (cpp.replace("    constexpr uint32_t ON_PARAMETER = 1024;", "    constexpr uint32_t ON_PARAMETER = 1024;\n    constexpr uint32_t ON_MODULE = 2048;"), c, "the constant ON_MODULE has no PYCO_SCRIPT_ON_MODULE"),
        (cpp, c.replace("uint32_t entry_size", "uint32_t entry_size").replace("bool pyco_script_is_valid(const", "uint32_t pyco_script_is_valid(const"), "version.txt ends with"),
        (cpp, c.replace("#define PYCO_SCRIPT_C_VERSION ", "#define PYCO_SCRIPT_C_VERSION 9"), "version.txt ends with"),
    ]
    missed = [f"nothing planted, and told: {line}" for line in held(cpp, c, version)]
    for number, (one, other, words) in enumerate(planted):
        if one == cpp and other == c:
            missed.append(f"the plant {number} changes nothing: the header it is of is written in another way now")
        elif not any(words in line for line in held(one, other, version)):
            missed.append(f"the plant {number} isn't told: {words}")
    return missed


def main():
    given = [argument for argument in sys.argv[1:] if not argument.startswith("--")]
    options = dict(argument[2:].partition("=")[::2] for argument in sys.argv[1:] if argument.startswith("--"))
    if len(given) != 3 or not set(options) <= {"nm", "library", "host", "self-test"}:
        print(__doc__)
        return 2
    cpp, c, version = (open(path, encoding="utf-8").read() for path in given)
    wrong = self_test(cpp, c, version) if "self-test" in options else held(cpp, c, version)
    if "nm" in options:
        wrong += asked(c, options["nm"], options["library"], options["host"])
    for line in wrong:
        print("names.py:", line)
    if not wrong:
        print(f"names.py: {len(read_c(c)[0])} functions, {len(read_c(c)[1])} structs and {len(read_c(c)[2])} enums held")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
