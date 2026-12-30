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
# - **The out-of-line functions (AQ309, R18):** a family of rows run out of `_execute` (`_vector_rows`, entered by
#   `_vector_entry`) costs every row of it through the function's own frame, and no handler's line shows it: 005-09-1's
#   math rows, inlined there, grew its frame from 0x70 to 0x180 bytes and its stack accesses from 14 to 46, and the
#   matrix products' case gained an instruction, `transforms` 1.066 of 47967a8's. The table's `out_of_line` line holds
#   the function's frame (its `sub sp`s and pre-indexed pushes), its callee-saved registers stored, and its stack
#   accesses; each `in` line holds one row's case: its straight line from the function's jump-table entry for the row,
#   by the rule above (its next row's `br` ends it), to the three figures and its instruction count. Every row the
#   table gives kernels whose code has a case in a tabled function needs its `in` line, so a kernel's out-of-line row
#   is held in both places, and a row added to the family changes no other row's figures.
# Like dispatch_check.py it reads only a stamped object whose files are as stamped, and a Mach-O arm64 one, and
# otherwise fails, so nothing passes unchecked. Each run also plants a spill, a call and an adrp in a copy of the
# measured handlers, past the table's first handler, and sees each refused.
# Usage: python3 -I handler_check.py --stamp=<stamp> <vm.cpp.o> <opcodes.inc> <handler_table.txt>; --self-test;
# --measure <vm.cpp.o> <opcodes.inc> <function> prints a function's figures and each case's, to set the table.
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dispatch_check  # noqa: E402

FIGURES = ("bl", "stack", "adrp")
FUNCTION_FIGURES = ("frame", "saved", "stack")
CASE_FIGURES = FIGURES + ("instructions",)
CALLEE_SAVED = {f"x{n}" for n in range(19, 29)} | {f"d{n}" for n in range(8, 16)}


def read_table(path, with_kernels=False):
    """The table's held rows in order, (row, {figure: most}); with `with_kernels`, (row, {figure: most}, kernels) and
    the rows left out, (row, kernels), each kernels a set of kernel files' names (`-`, none)."""
    rows, left_out = [], []
    for line in open(path, encoding="utf-8"):
        fields = line.split("#", 1)[0].split()
        if not fields:
            continue
        kernels = lambda field: set() if field == "-" else set(field.split(","))
        if fields[0] in ("out_of_line", "in"):
            continue
        if fields[0] == "left_out" and len(fields) == 3:
            left_out.append((fields[1], kernels(fields[2])))
            continue
        if len(fields) != 5 or not all(field.isdigit() for field in fields[1:4]):
            raise SystemExit(f"handler_check: a table line is not `<row> <bl> <stack> <adrp> <kernels>` or `left_out <row> <kernels>`: {line.rstrip()}")
        rows.append((fields[0], dict(zip(FIGURES, (int(field) for field in fields[1:4]))), kernels(fields[4])))
    if with_kernels:
        return rows, left_out
    return [(name, most) for name, most, _kernels in rows]


def read_out_of_line(path):
    """The table's out-of-line functions, {function: {figure: most}}, and their rows' cases, [(function, row,
    {figure: most})], in order."""
    functions, cases = {}, []
    for line in open(path, encoding="utf-8"):
        fields = line.split("#", 1)[0].split()
        if fields[:1] == ["out_of_line"]:
            if len(fields) != 5 or not all(field.isdigit() for field in fields[2:]):
                raise SystemExit(f"handler_check: not `out_of_line <function> <frame> <saved> <stack>`: {line.rstrip()}")
            functions[fields[1]] = dict(zip(FUNCTION_FIGURES, (int(field) for field in fields[2:])))
        elif fields[:1] == ["in"]:
            if len(fields) != 7 or not all(field.isdigit() for field in fields[3:]):
                raise SystemExit(f"handler_check: not `in <function> <row> <bl> <stack> <adrp> <instructions>`: {line.rstrip()}")
            cases.append((fields[1], fields[2], dict(zip(CASE_FIGURES, (int(field) for field in fields[3:])))))
    for function, row, _most in cases:
        if function not in functions:
            raise SystemExit(f"handler_check: `in {function} {row}` names a function no `out_of_line` line holds")
    return functions, cases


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


def _function(path, name):
    """The function `name`'s instructions by address (vm's internal-linkage `<name>`), and the target of each
    relocation by the address it patches."""
    lines = dispatch_check._run(["xcrun", "llvm-objdump", "-d", "-r", "--no-show-raw-insn", path]).split("\n")
    mangled = f"vmL{len(name)}{name}E"
    first = next((i for i, line in enumerate(lines) if mangled in line and line.endswith(">:") and "cold" not in line), None)
    if first is None:
        raise SystemExit(f"handler_check: no function {name} in {path}")
    code, targets, at = {}, {}, None
    for line in lines[first + 1:]:
        if line.endswith(">:"):
            break
        match = re.match(r"\s*([0-9a-f]+):\s+(.*)", line)
        relocation = re.match(r"\s*([0-9a-f]+):\s+ARM64_RELOC_\w+\s+(\S+)", line)
        if relocation:
            targets[int(relocation.group(1), 16)] = relocation.group(2)
        elif match:
            at = int(match.group(1), 16)
            code[at] = match.group(2).strip()
    return code, targets


def function_figures(code):
    """A function's frame, callee-saved registers stored and stack accesses: the frame from its prologue (its first
    20 instructions), every stack access in its whole code."""
    prologue = [code[at] for at in sorted(code)[:20]]
    frame = sum(int(m.group(1), 16) for i in prologue for m in [re.match(r"sub\tsp, sp, #0x([0-9a-f]+)", i)] if m)
    frame += sum(int(m.group(1), 16) for i in prologue for m in [re.search(r"\[sp, #-0x([0-9a-f]+)\]!", i)] if m)
    saved = set()
    for i in prologue:
        stored = re.match(r"(stp|str)\t(\w+)(?:, (\w+))?, \[sp", i)
        if stored:
            saved |= {register for register in stored.group(2, 3) if register in CALLEE_SAVED}
    return {"frame": frame, "saved": len(saved), "stack": sum(1 for i in code.values() if re.search(r"\[(sp|x29)\b", i))}


def cases_of(path, opcodes_path, name):
    """The function's case of each row its jump table holds, {row: straight line}, by the row's place there (vm.cpp's
    `_case_of`: a primary row's code, or 256 and an extended row's), from its one jump table:
    `adrp`/`add` of the table into a register, `adr` of the base, `ldrb`/`ldrh` of the entry, `add` of the base and the
    entry shifted, `br`; the rows past the table's bound, and those whose entry is the out-of-range target, have none."""
    code, targets = _function(path, name)
    order = sorted(code)
    pages = _rows(opcodes_path)
    rows = {first + code: row for first, page in ((0, "primary"), (256, "extended")) for code, row in enumerate(pages[page])}
    for index, at in enumerate(order):
        load = re.match(r"ldr(b|h)\tw\d+, \[(x\d+), x\d+(?:, lsl #1)?\]", code[at])
        if not load or index < 4 or not code[order[index + 2]].startswith("br\t"):
            continue
        base = re.match(r"adr\tx\d+, 0x([0-9a-f]+)", code[order[index - 1]])
        bound = re.match(r"cmp\tw\d+, #0x([0-9a-f]+)", code[order[index - 3]])
        lowest = re.match(r"sub\tw\d+, w\d+, #0x([0-9a-f]+)", code[order[index - 4]])
        out_of_range = re.match(r"b\.hi\t0x([0-9a-f]+)", code[order[index - 2]])
        table = next((targets[a] for a in order if a in targets and targets[a].startswith("lJTI")
                      and re.match(rf"adrp\t{load.group(2)},", code[a])), None)
        shift = re.match(r"add\tx\d+, x\d+, x\d+, lsl #(\d+)", code[order[index + 1]])
        if not (base and bound and out_of_range and table and shift):
            raise SystemExit(f"handler_check: {name}'s jump table at 0x{at:x} is not of the shape this measure reads")
        lowest = int(lowest.group(1), 16) if lowest else 0
        data, offset = _section_bytes(path, table)
        size = 1 if load.group(1) == "b" else 2
        found = {}
        for entry in range(int(bound.group(1), 16) + 1):
            value = int.from_bytes(data[offset + size * entry:offset + size * (entry + 1)], "little")
            label = int(base.group(1), 16) + (value << int(shift.group(1)))
            if label != int(out_of_range.group(1), 16) and lowest + entry in rows:
                found[rows[lowest + entry]] = straight_line(code, label)[0]
        return code, found
    raise SystemExit(f"handler_check: no jump table in {name}")


def _section_bytes(path, symbol):
    """The object's bytes and the offset of the local symbol `symbol` in them."""
    match = re.search(r"([0-9a-f]+) s " + re.escape(symbol) + r"$", dispatch_check._run(["xcrun", "llvm-nm", "-a", path]), re.M)
    if not match:
        raise SystemExit(f"handler_check: no {symbol} in {path}")
    address = int(match.group(1), 16)
    commands = dispatch_check._run(["otool", "-l", path]).split("\n")
    for index, line in enumerate(commands):
        if line.strip().startswith("sectname"):
            fields = dict(item.split()[:2] for item in commands[index:index + 8] if len(item.split()) >= 2)
            start, size, offset = int(fields["addr"], 16), int(fields["size"], 16), int(fields["offset"])
            if start <= address < start + size:
                return open(path, "rb").read(), offset + address - start
    raise SystemExit(f"handler_check: no section holds {symbol}")


def case_figures(line):
    """A case's straight line's four figures."""
    return dict(figures(line), instructions=len(line))


def check_out_of_line(functions, cases, measured, kernel_rows):
    """The refusals of the out-of-line functions, as lines: `measured` is {function: (its figures, {row: line})}, and
    `kernel_rows` the rows the handler table gives kernels."""
    problems = []
    for function, most in functions.items():
        found, lines = measured[function]
        for figure in FUNCTION_FIGURES:
            if found[figure] > most[figure]:
                problems.append(f"{function}: {figure} {found[figure]}, past the table's {most[figure]}")
        held = {row for f, row, _most in cases if f == function}
        for row in sorted((set(lines) & kernel_rows) - held):
            problems.append(f"{function}: {row}, a kernel's row, has a case and no `in` line")
    for function, row, most in cases:
        lines = measured[function][1]
        if row not in lines:
            problems.append(f"{function} {row}: no case of that row in its jump table")
            continue
        found = case_figures(lines[row])
        for figure in CASE_FIGURES:
            if found[figure] > most[figure]:
                problems.append(f"{function} {row}: {found[figure]} {figure}, past the table's {most[figure]}")
    return problems


def planted_out_of_line(functions, cases, measured, kernel_rows):
    """A spill and an added instruction planted, each alone, in a copy of the cases past the table's first (its last
    and its middle), and a larger frame and a saved pair in a copy of each function's figures; held when each is
    refused by that plant alone."""
    held = not check_out_of_line(functions, cases, measured, kernel_rows)
    for function, row, _most in [cases[-1], cases[len(cases) // 2]] if cases else []:
        for plant, figure in (("str\tx27, [sp, #0x70]", "stack"), ("mov\tx1, x22", "instructions")):
            figures_of, lines = measured[function]
            copy = dict(measured)
            copy[function] = (figures_of, dict(lines, **{row: [plant] + lines[row]}))
            found = check_out_of_line(functions, cases, copy, kernel_rows)
            if not found or not all(problem.startswith(f"{function} {row}:") for problem in found) or not any(f" {figure}, past" in problem for problem in found):
                print(f"handler_check: self-test: `{plant}` planted in {function}'s {row}: {found}")
                held = False
    for function in functions:
        for figure, more in (("frame", 0x10), ("saved", 2), ("stack", 1)):
            figures_of, lines = measured[function]
            copy = dict(measured)
            copy[function] = (dict(figures_of, **{figure: figures_of[figure] + more}), lines)
            found = check_out_of_line(functions, cases, copy, kernel_rows)
            if len(found) != 1 or not found[0].startswith(f"{function}: {figure} "):
                print(f"handler_check: self-test: {function}'s {figure} raised by {more}: {found}")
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
    held = _self_test_out_of_line() and held
    print(f"handler_check: self-test {'passed' if held else 'FAILED'}: the good set, 4 plants in 2 handlers, and 2 shapes;"
          f" the out-of-line function's figures and cases, 4 plants in 2 cases, 3 raised figures, and 3 shapes")
    return held


def _self_test_out_of_line():
    """The out-of-line rules on a function given: a good one passes, each plant is refused alone, and so are a kernel's
    row with a case and no `in` line, an `in` line whose row has no case, and the prologue read from instructions."""
    loop = ["ldr\tw1, [x19, #0x8]!", "and\tw8, w1, #0xff", "cmp\tw8, #0xf6", "b.ne\t0x900", "br\tx9"]
    functions = {"_rows": {"frame": 0x70, "saved": 8, "stack": 14}}
    cases = [("_rows", "matrix_vector", {"bl": 1, "stack": 0, "adrp": 0, "instructions": 8}),
             ("_rows", "matrix_multiply", {"bl": 1, "stack": 0, "adrp": 0, "instructions": 8}),
             ("_rows", "vector_add", {"bl": 0, "stack": 0, "adrp": 0, "instructions": 9})]
    product = ["ldr\tw2, [x19, #0x4]", "mov\tx0, x21", "bl\t0x0 <_vector_product>"] + loop
    lines = {"matrix_vector": product, "matrix_multiply": product, "vector_add": ["ldr\tq0, [x8]"] * 4 + loop,
             "vector_math": ["bl\t0x0 <_vector_math>"] + loop}
    kernel_rows = {"matrix_vector", "matrix_multiply", "vector_add", "copy"}
    measured = {"_rows": ({"frame": 0x70, "saved": 8, "stack": 14}, lines)}
    held = planted_out_of_line(functions, cases, measured, kernel_rows)
    shapes = {"a kernel's row with no `in` line": (cases[:2], measured),
              "an `in` line with no case": (cases, {"_rows": (measured["_rows"][0], {k: v for k, v in lines.items() if k != "vector_add"})})}
    for name, (table, shape) in shapes.items():
        if len(check_out_of_line(functions, table, shape, kernel_rows)) != 1:
            print(f"handler_check: self-test: {name}: not refused alone")
            held = False
    prologue = ["sub\tsp, sp, #0x70", "stp\tx26, x25, [sp, #0x20]", "stp\tx24, x23, [sp, #0x30]", "stp\tx22, x21, [sp, #0x40]",
                "stp\tx20, x19, [sp, #0x50]", "stp\tx29, x30, [sp, #0x60]", "add\tx29, sp, #0x60", "str\tx8, [sp, #0x18]"]
    if function_figures(dict(enumerate(prologue))) != {"frame": 0x70, "saved": 8, "stack": 6}:
        print(f"handler_check: self-test: a prologue read as {function_figures(dict(enumerate(prologue)))}")
        held = False
    return held


def main(arguments):
    if "--self-test" in arguments:
        return 0 if self_test() else 1
    if arguments[:1] == ["--measure"]:
        path, opcodes, name = arguments[1:]
        code, lines = cases_of(path, opcodes, name)
        print(f"out_of_line {name} " + " ".join(str(function_figures(code)[f]) for f in FUNCTION_FIGURES))
        for row, line in lines.items():
            print(f"in {name} {row} " + " ".join(str(case_figures(line)[f]) for f in CASE_FIGURES))
        return 0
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
    # The out-of-line functions and their rows' cases (AQ309, R18).
    functions, cases = read_out_of_line(table_path)
    measured = {}
    for name in functions:
        code, found = cases_of(path, opcodes, name)
        measured[name] = (function_figures(code), found)
    kernel_rows = {name for name, _most, kernels in read_table(table_path, with_kernels=True)[0] if kernels}
    out_of_line = check_out_of_line(functions, cases, measured, kernel_rows)
    for problem in out_of_line:
        print(f"handler_check: {problem}")
    out_of_line_plants = planted_out_of_line(functions, cases, measured, kernel_rows) if not out_of_line else True
    shown = {name: " ".join(f"{f} {measured[name][0][f]}" for f in FUNCTION_FIGURES) for name in functions}
    print(f"handler_check: {len(functions)} out-of-line function(s) ({'; '.join(f'{n}: {v}' for n, v in shown.items())}) and "
          f"{len(cases)} case(s) within the table: {'held' if not out_of_line else 'NOT HELD'}, {len(out_of_line)} past it; "
          f"{'each plant refused' if not out_of_line and out_of_line_plants else 'plants not tried' if out_of_line else 'a plant NOT refused: FAILED'}")
    return 0 if not problems and plants and not out_of_line and out_of_line_plants and self_test() else 1

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
