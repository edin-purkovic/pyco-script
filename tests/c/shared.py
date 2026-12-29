#!/usr/bin/env python3
"""tests/c/shared.py: holds pyco_script_c, the shared library of the C functions (cmake/pyco_script_c_library.cmake), by a
host that can load a library and link none (plans/007-boundary 08, U9).

    python3 -I tests/c/shared.py <pyco_script_c.h> <the library> [--nm=<nm>] [--needs=<otool or readelf>] [--lldb=<lldb>]

- **What it shows:** each function of the header, and nothing else, by the symbols of the library (`--nm`).
- **What it needs:** the C library alone, no C++ runtime, by what it names (`--needs`) and by its symbols.
- **A host in Python,** by ctypes: every function asked for by its name; the version; and the README's example, a module
  with a function that the script calls back, a program compiled, called, and a trap read. The host's types are made
  here from the header itself, every struct and every signature, so that a binding can be made from it is held too.

It prints what it held, and ends 1 at the first thing that is wrong. The host is a process of its own, under lldb where
there is one, so a crash says where it was."""
import ctypes
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
from names import CONSTANT, PREFIX, bare, read_c  # noqa: E402

PLAIN = {
    "void": None, "bool": ctypes.c_bool, "char": ctypes.c_char, "float": ctypes.c_float, "double": ctypes.c_double, "size_t": ctypes.c_size_t,
    **{f"{sign}int{bits}_t": getattr(ctypes, f"c_{sign}int{bits}") for sign in ("", "u") for bits in (8, 16, 32, 64)},
}

SCRIPT = b"""import game

export damage :: function(attack int, armor int) int {
    game.log("{attack} against {armor}")
    return attack / armor
}
"""


def wrong(text):
    print(f"shared.py: {text}")
    sys.exit(1)


class binding_t:
    """The header's enums, structs and functions as ctypes has them, each by its name after `pyco_script_`, and the enums'
    values by theirs."""

    def __init__(self, header, library):
        self.types = dict(PLAIN)
        text = bare(header)
        for name in re.findall(rf"typedef uint32_t {PREFIX}(\w+);", text):
            self.types[PREFIX + name] = ctypes.c_uint32
        self.values = {}
        for body in re.findall(rf"typedef uint32_t {PREFIX}\w+;\s*enum\s*\{{(.*?)\}}", text, re.S):
            value = -1
            for each in filter(str.strip, body.split(",")):
                name, _, written = each.partition("=")
                value = int(written, 0) if written.strip() else value + 1
                self.values[name.strip().removeprefix(CONSTANT)] = value
        for kind, name, body in re.findall(rf"typedef (struct|union) PYCO_SCRIPT_MAY_ALIAS {PREFIX}(\w+)\s*\{{(.*?)\n    \}}", text, re.S):
            made = type(name, (ctypes.Structure if kind == "struct" else ctypes.Union,), {"_fields_": [each for part in body.split(";") if part.strip() for each in self.members(part)]})
            self.types[PREFIX + name] = made
        self.library = ctypes.CDLL(library)
        self.functions = 0
        for result, name, given in re.findall(rf"^    ([\w ]+?[ *]+){PREFIX}(\w+)\(([^;{{}}]*)\);", text, re.M):
            try:
                function = getattr(self.library, PREFIX + name)
            except AttributeError:
                wrong(f"the library has no {PREFIX}{name}")
            function.restype = self.type_of(result)
            function.argtypes = [] if given.strip() == "void" else [self.type_of(part) for part in self.apart(given)]
            setattr(self, name, function)
            self.functions += 1

    @staticmethod
    def apart(given):
        """What stands between the commas of a list that aren't inside a parenthesis."""
        parts, depth = [""], 0
        for letter in given:
            depth += (letter == "(") - (letter == ")")
            if letter == "," and depth == 0:
                parts.append("")
            else:
                parts[-1] += letter
        return parts

    def type_of(self, written):
        """The type of a declaration, its name with it or not."""
        if found := re.match(r"\s*(.*?)\(\*\w+\)\((.*)\)\s*$", written, re.S):
            return ctypes.CFUNCTYPE(self.type_of(found[1]), *[self.type_of(part) for part in self.apart(found[2])])
        words = re.sub(r"\b(const|struct)\b", " ", written)
        name = re.match(r"\s*(\w+)", words)[1]
        if "*" in words:
            return ctypes.c_char_p if name == "char" else ctypes.c_void_p
        return self.types[name]

    def members(self, written):
        if "(*" in written:
            return [(re.search(r"\(\*(\w+)\)", written)[1], self.type_of(written))]
        found = re.match(r"\s*((?:const |struct )*\w+[ *]+)(.*)", written, re.S)
        held = self.type_of(found[1])
        made = []
        for name in found[2].split(","):
            many = re.match(r"\s*(\w+)\s*(?:\[(\d+)\])?\s*$", name)
            made.append((many[1], held * int(many[2]) if many[2] else held))
        return made


def text_of(text):
    return ctypes.string_at(text.data, text.length).decode()


def host(header, library):
    """The README's host, in Python: what its script logs, what it gives, and the trap of a division by nothing."""
    pyco = binding_t(header, library)
    number = int(re.search(r"#define PYCO_SCRIPT_C_VERSION (\d+)", header)[1])
    if pyco.c_version() != number:
        wrong(f"the library says it is version {pyco.c_version()}, and the header is {number}")
    types = {name[len(PREFIX) :]: made for name, made in pyco.types.items() if name.startswith(PREFIX)}
    said = []

    def log(call, _):
        line = pyco.argument_bytes(call, 0, ctypes.sizeof(types["string_t"]))
        said.append(text_of(pyco.text_of(types["string_t"].from_address(line))))

    called = dict(types["function_row_t"]._fields_)["called"](log)  # kept as long as the host
    made = pyco.create_host(None)
    row = types["function_row_t"](name=b"log", signature=b"function(line string)", called=called)
    pyco.add_function(pyco.add_module(made, b"game"), ctypes.byref(row))
    compiler = pyco.create_compiler(None)
    program = ctypes.c_void_p()
    options = types["compile_options_t"](host=made)
    kept = ctypes.create_string_buffer(SCRIPT, len(SCRIPT))
    if pyco.compile_text(compiler, types["text_t"](data=ctypes.addressof(kept), length=len(SCRIPT)), ctypes.byref(options), ctypes.byref(program)) != pyco.values["COMPILED_COMPILED"]:
        wrong(f"the program didn't compile: {text_of(pyco.diagnostics_text(compiler))}")
    why = types["reason_t"]()
    damage = pyco.find(program, b"damage", b"function(attack int, armor int) int", ctypes.byref(why))
    if why.length > 0:
        wrong(f"`damage` isn't found: {why.text.decode()}")
    context = pyco.create_context(None)

    def call(*given):
        held = [ctypes.c_int32(value) for value in (*given, 0)]
        values = (types["argument_t"] * len(held))(*[types["argument_t"](address=ctypes.addressof(each), size=4) for each in held])
        return pyco.call(context, damage, values, len(held), None), held[-1].value

    returned = call(12, 5)
    trapped = call(12, 0)
    trap = text_of(pyco.render_trap(context))
    pyco.destroy_context(context)
    pyco.destroy_program(program)
    pyco.destroy_compiler(compiler)
    pyco.destroy_host(made)
    if returned != (pyco.values["CALL_STATUS_RETURNED"], 2) or trapped[0] != pyco.values["CALL_STATUS_TRAPPED"] or said != ["12 against 5", "12 against 0"] or "division_by_zero" not in trap or "damage" not in trap:
        wrong(f"the calls gave {returned} and {trapped}, the script said {said}, and the trap reads: {trap}")
    print(f"shared.py: a host in Python held: {pyco.functions} functions found by name, a call, a call back, and a trap in words")


def main():
    given = dict(argument[2:].split("=", 1) for argument in sys.argv[1:] if argument.startswith("--") and "=" in argument)
    path, library = [argument for argument in sys.argv[1:] if not argument.startswith("--")]
    header = open(path, encoding="utf-8").read()
    if "--host" in sys.argv:
        host(header, library)
        return
    wanted = {PREFIX + name for name in read_c(header)[0]}
    if given.get("nm"):
        # A Mach-O symbol has an underscore of its own before it.
        flags = ["-gU"] if sys.platform == "darwin" else ["-D", "--defined-only"]
        listed = subprocess.run([given["nm"], *flags, library], capture_output=True, text=True, check=True).stdout
        shown = {re.sub(r"@.*", "", line.split()[-1]) for line in listed.split("\n") if len(line.split()) == 3}
        shown = {name[1:] if sys.platform == "darwin" else name for name in shown}
        if shown != wanted:
            wrong(f"it shows {', '.join(sorted(shown - wanted)) or 'nothing'} past the header's functions, and not {', '.join(sorted(wanted - shown)) or 'one less'}")
        asked = subprocess.run([given["nm"], "-u" if sys.platform == "darwin" else "-uD", library], capture_output=True, text=True, check=True).stdout
        runtime = sorted({name for name in re.findall(r"\S+$", asked, re.M) if re.match(r"_{0,2}(_Z|_?_cxa_|_?_gxx_)", name)})
        if runtime:
            wrong(f"it asks for a C++ runtime: {', '.join(runtime)}")
        print(f"shared.py: it shows the header's {len(wanted)} functions and nothing else")
    if given.get("needs"):
        named = subprocess.run([given["needs"], "-L" if sys.platform == "darwin" else "-d", library], capture_output=True, text=True, check=True).stdout
        needs = re.findall(r"^\t(\S+) \(", named, re.M) if sys.platform == "darwin" else re.findall(r"\(NEEDED\).*\[(.*)\]", named)
        others = [name for name in needs if not re.search(r"pyco_script_c|/libSystem\.|^lib[cm]\.so|^ld-linux", name)]
        if others:
            wrong(f"it needs {', '.join(others)}")
        print("shared.py: it needs the C library alone")
    sys.stdout.flush()
    command = [sys.executable, "-I", os.path.abspath(__file__), path, library, "--host"]
    if given.get("lldb"):
        # An interpreter may start another in its place, as macOS's framework does.
        command = [given["lldb"], "--batch", "-o", "settings set target.process.stop-on-exec false", "-o", "process launch -X false", "-k", "bt 12", "-k", "process kill", "-k", "quit", "--", *command]
    ran = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
    lines = [line.rstrip("\r") for line in ran.stdout.split("\n") if line.startswith("shared.py: ")]
    print("\n".join(lines))
    if not lines or " held: " not in lines[-1]:
        wrong(f"the host ended {ran.returncode}:\n{ran.stdout[-3000:]}\n{ran.stderr[-2000:]}")


main()
