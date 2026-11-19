#!/usr/bin/env python3
# tools/verification/handler_check.py: the hot handlers of the computed-goto VM's release `_execute` held to an absolute
# table (AQ301). A handler that spills a value the dispatch loop keeps in a register (the frame record, the dispatch
# table's base) or calls out of line costs every kernel that runs it, and no source line says so: 005-08-1d's
# out-of-line vector rows cost the call and return handlers a callee-saved register (release [sp] 6 and 4 against
# dd85112's 4 and 1, calls_1 and calls_4 20 to 40% slower), and 005-08-2's in-place rows called `_vector_wide` and the
# hot/cold splitter's `_execute (.cold.N)`. The dispatch check (dispatch_check.py) holds neither.
# - **A handler's straight line:** from its row's label in the `_PRIMARY` or `_EXTENDED` table, every unconditional
#   branch followed and no conditional one, up to its first indirect `br` (its dispatch) or a `ret`; dispatch_check.py's
#   walk. A conditional branch's target is a slow path and is not counted.
# - **Its three figures:** the `bl`s, the stack accesses (an operand on sp or x29, the frame pointer a spill may use
#   instead, AQ197) and the `adrp`s, each at most the table's (handler_table.txt). A row the table names whose straight
#   line reaches no `br` is refused, as is a row the object's tables do not hold.
# The table is dd85112's release `_execute`, never a cut's base, with each exception written in it with its reason, so a
# regression is not carried into the next base. Release alone is tabled: dev's handlers hold its asserts' calls and
# spills (call 34 stack accesses at dd85112, 35 at 005-08-2c), whose figures move with any assert added, so dev keeps
# dispatch_check.py's rules alone.
# Like dispatch_check.py it reads only a stamped object whose files are as stamped, and a Mach-O arm64 one, and
# otherwise fails, so nothing passes unchecked. Each run also plants a spill, a call and an adrp in a copy of the
# measured handlers, past the table's first handler, and sees each refused.
# Usage: python3 -I handler_check.py --stamp=<stamp> <vm.cpp.o> <opcodes.inc> <handler_table.txt>; --self-test.
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dispatch_check  # noqa: E402

FIGURES = ("bl", "stack", "adrp")


def read_table(path):
    """The table's rows in order: (row, {figure: most})."""
    rows = []
    for line in open(path, encoding="utf-8"):
        fields = line.split("#", 1)[0].split()
        if not fields:
            continue
        if len(fields) != 4 or not all(field.isdigit() for field in fields[1:]):
            raise SystemExit(f"handler_check: a table line is not `<row> <bl> <stack> <adrp>`: {line.rstrip()}")
        rows.append((fields[0], dict(zip(FIGURES, (int(field) for field in fields[1:])))))
    return rows


def _rows(opcodes_path):
    """Each page's rows in code order."""
    found = re.findall(r"^PYCO_SCRIPT_OPCODE\((\w+), (\w+), (\w+),", open(opcodes_path, encoding="utf-8").read(), re.M)
    return {page: [name for name, _format, at in found if at == page] for page in ("primary", "extended")}


def _table_words(path, symbol):
    """The words of the dispatch table `symbol` (`_PRIMARY`, `_EXTENDED`) in the object, and where they start."""
    symbols = dispatch_check._run(["xcrun", "llvm-nm", path])
    match = re.search(r"([0-9a-f]+) s \S+E\d+" + symbol + r"\b", symbols)
    if not match:
        raise SystemExit(f"handler_check: no {symbol} table in {path}")
    address = int(match.group(1), 16)
    commands = dispatch_check._run(["otool", "-l", path]).split("\n")
    data = open(path, "rb").read()
    for index, line in enumerate(commands):
        if line.strip().startswith("sectname"):
            fields = dict(item.split()[:2] for item in commands[index:index + 8] if len(item.split()) >= 2)
            start, size, offset = int(fields["addr"], 16), int(fields["size"], 16), int(fields["offset"])
            if start <= address < start + size:
                return data, offset + address - start
    raise SystemExit(f"handler_check: no section holds the {symbol} table")


def straight_line(code, label):
    """The handler's straight line from `label`, and whether it reached a `br`."""
    line, at, taken = [], label, 0
    while at in code and len(line) < 400:
        instruction = code[at]
        jump = re.match(r"b\t0x([0-9a-f]+)", instruction)
        if jump and taken < 16:
            taken += 1
            at = int(jump.group(1), 16)
            continue
        line.append(instruction)
        if instruction.startswith("br\t"):
            return line, True
        if instruction.startswith("ret"):
            break
        at += 4
    return line, False


def figures(line):
    """A straight line's three figures."""
    return {"bl": sum(1 for i in line if re.match(r"bl\t", i)),
            "stack": sum(1 for i in line if re.search(r"\[(sp|x29)\b", i)),
            "adrp": sum(1 for i in line if re.match(r"adrp\t", i))}


def measure(path, opcodes_path, names):
    """Each named row's straight line, and whether it reached a `br`; a row no table holds is absent."""
    pages = _rows(opcodes_path)
    code, start = dispatch_check._code(path)
    lines = {}
    for page, symbol in (("primary", "_PRIMARY"), ("extended", "_EXTENDED")):
        data, base = _table_words(path, symbol)
        for index, name in enumerate(pages[page]):
            if name in names:
                label = struct.unpack_from("<Q", data, base + 8 * index)[0] + start
                lines[name] = straight_line(code, label)
    return lines


def check(table, lines):
    """The refusals, as lines; none when every named handler is within the table."""
    problems = []
    for name, most in table:
        if name not in lines:
            problems.append(f"{name}: no handler of that row in the object's tables")
            continue
        line, reached = lines[name]
        if not reached:
            problems.append(f"{name}: its straight line reaches no dispatch")
        found = figures(line)
        for figure in FIGURES:
            if found[figure] > most[figure]:
                shown = [i for i in line if figure == "bl" and re.match(r"bl\t", i) or figure == "stack" and re.search(r"\[(sp|x29)\b", i) or figure == "adrp" and re.match(r"adrp\t", i)]
                problems.append(f"{name}: {found[figure]} {figure}, past the table's {most[figure]}: " + " | ".join(shown[:4]))
    return problems


def planted(table, lines):
    """A spill, a call and an adrp planted, each alone, in a copy of the handlers past the table's first (its last row,
    and its middle one); held when each is refused by that plant alone."""
    held = not check(table, lines)
    names = [table[-1][0], table[len(table) // 2][0]]
    for name in names:
        for plant in ("str\tx27, [sp, #0x70]", "ldur\tx8, [x29, #-0x18]", "bl\t0x0 <__ZN11pyco_script2vm12_vector_wide>", "adrp\tx23, 0x9000"):
            line, reached = lines[name]
            copy = dict(lines)
            copy[name] = ([plant] + line, reached)
            found = check(table, copy)
            if len(found) != 1 or not found[0].startswith(name + ":"):
                print(f"handler_check: self-test: `{plant}` planted in {name}: {len(found)} refusals, not 1")
                held = False
    return held


def self_test():
    """The rules on handlers given, so no object decides whether the check works: a good set passes, and each plant
    is refused alone, as is a handler with no dispatch and a row missing."""
    dispatch = ["ldr\tw26, [x22, #0x4]!", "add\tx8, x23, w26, uxtb #3", "ldr\tx8, [x8]", "br\tx8"]
    table = [("call", {"bl": 0, "stack": 4, "adrp": 1}), ("step", {"bl": 0, "stack": 1, "adrp": 0}),
             ("move", {"bl": 0, "stack": 0, "adrp": 0}), ("vector_add", {"bl": 0, "stack": 0, "adrp": 0})]
    good = {"call": (["ldr\tx8, [sp, #0x50]"] * 4 + ["adrp\tx23, 0x9000"] + dispatch, True),
            "step": (["add\tx24, x24, #0x1", "ldr\tx8, [sp, #0x50]"] + dispatch, True),
            "move": (["ldr\tx8, [x27, w9, uxtw #3]"] + dispatch, True), "vector_add": (["ldr\tq0, [x8]"] + dispatch, True)}
    held = planted(table, good)
    shapes = {"no dispatch": dict(good, move=(["ldr\tx8, [x27]"], False)),
              "a row missing": {name: value for name, value in good.items() if name != "vector_add"}}
    for name, shape in shapes.items():
        if len(check(table, shape)) != 1:
            print(f"handler_check: self-test: {name}: not refused alone")
            held = False
    print(f"handler_check: self-test {'passed' if held else 'FAILED'}: the good set, 4 plants in 2 handlers, and 2 shapes")
    return held


def main(arguments):
    if "--self-test" in arguments:
        return 0 if self_test() else 1
    stamps = [argument[len("--stamp="):] for argument in arguments if argument.startswith("--stamp=")]
    arguments = [argument for argument in arguments if not argument.startswith("--stamp=")]
    path, opcodes, table_path = arguments
    why = dispatch_check.stale(path, stamps[0]) if stamps else "no --stamp given: the object's build is not known to have run"
    if why:
        print(f"handler_check: {why}; nothing was checked: FAILED")
        return 1
    kind = dispatch_check._run(["file", path])
    if "Mach-O" not in kind or "arm64" not in kind:
        print(f"handler_check: {path} is no Mach-O arm64 object, so nothing was checked: FAILED")
        return 1
    table = read_table(table_path)
    lines = measure(path, opcodes, {name for name, _most in table})
    problems = check(table, lines)
    for problem in problems:
        print(f"handler_check: {problem}")
    totals = {figure: sum(figures(lines[name][0])[figure] for name, _most in table if name in lines) for figure in FIGURES}
    plants = planted(table, lines) if not problems else True
    print(f"handler_check: {len(table)} handlers within the table: {'held' if not problems else 'NOT HELD'}, "
          f"{len(problems)} past it; together bl {totals['bl']}, stack {totals['stack']}, adrp {totals['adrp']}; "
          f"{'8 plants in the measured handlers each refused' if not problems and plants else 'plants not tried' if problems else 'a plant NOT refused: FAILED'}")
    return 0 if not problems and plants and self_test() else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
