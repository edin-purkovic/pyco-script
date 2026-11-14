#!/usr/bin/env python3
# tools/verification/dispatch_check.py: the computed-goto VM's dispatch as its object holds it (AQ194). Two rules,
# each a cause of AQ194's slowdown that no source line controls and the timed kernels alone would find a stage late:
# - **each primary row's handler ends in a dispatch of its own:** of the indirect `br`s its code reaches from its label
#   (every branch followed, up to a `br`, a `ret` or another row's label), one is reached by no other row. A shared
#   dispatch is one branch the predictor learns for every row (the compiler's tail merging, which CMakeLists.txt turns
#   off for vm.cpp). Rows whose body is a jump into shared code (a call, a return, a trap, the jump table) are exempt,
#   by their formats below.
# - **the step row keeps `steps` in a register:** its handler bumps a register by one and stores nothing to the
#   stack, so no body has taken the count's address (vm.cpp, at `steps`' declaration).
# It prints a third figure and fails on none: the dispatches that load the next word through a copy of pc (AQ195), the
# register allocator's choice, which costs mandelbrot 13% and which no source line was found to move.
# It reads the object's disassembly (llvm-objdump) and the `_PRIMARY` table's words, the handlers' offsets in
# `_execute`, from a Mach-O arm64 object. Elsewhere it says it checked nothing and fails, so no platform passes
# unchecked. Usage: python3 -I dispatch_check.py <vm.cpp.o> <opcodes.inc> [--self-test]
import re
import struct
import subprocess
import sys

# The formats whose body is a `goto` into shared code (vm.cpp's PYCO_SCRIPT_VM_BODY_* of one line).
EXEMPT_FORMATS = {"switch_table", "call", "return_values", "trap"}


def _run(arguments):
    return subprocess.run(arguments, capture_output=True, text=True, check=True).stdout


def primary_rows(opcodes_path):
    """The primary page's rows in code order: (name, whether its format is exempt)."""
    rows = re.findall(r"^PYCO_SCRIPT_OPCODE\((\w+), (\w+), (\w+),", open(opcodes_path, encoding="utf-8").read(), re.M)
    return [(name, format_name in EXEMPT_FORMATS) for name, format_name, page in rows if page == "primary"]


def _table(path):
    """The _PRIMARY table's bytes in the object, and where they start."""
    symbols = _run(["xcrun", "llvm-nm", path])
    address = int(re.search(r"([0-9a-f]+) s \S+E8_PRIMARY", symbols).group(1), 16)
    commands = _run(["otool", "-l", path]).split("\n")
    data = open(path, "rb").read()
    for index, line in enumerate(commands):
        if line.strip().startswith("sectname"):
            fields = dict(item.split()[:2] for item in commands[index:index + 8] if len(item.split()) >= 2)
            start, size, offset = int(fields["addr"], 16), int(fields["size"], 16), int(fields["offset"])
            if start <= address < start + size:
                return data, offset + address - start
    raise SystemExit("dispatch_check: no section holds the _PRIMARY table")


def _code(path):
    """_execute's instructions by address, and its start."""
    lines = _run(["xcrun", "llvm-objdump", "-d", "--no-show-raw-insn", path]).split("\n")
    first = next(i for i, line in enumerate(lines) if "vmL8_executeE" in line and line.endswith(">:") and "cold" not in line)
    start = int(lines[first].split()[0], 16)
    code = {}
    for line in lines[first + 1:]:
        if line.endswith(">:"):
            break
        match = re.match(r"\s*([0-9a-f]+):\s+(.*)", line)
        if match:
            code[int(match.group(1), 16)] = match.group(2).strip()
    return code, start


def handlers(path, rows):
    """Each row's code from its label: its straight-line path (unconditional branches followed, conditional ones not,
    up to its first indirect `br`), that branch or None, and the indirect branches every branch followed reaches."""
    data, base = _table(path)
    code, start = _code(path)
    labels, shared = {}, {}
    for index, (name, _exempt) in enumerate(rows):
        label = struct.unpack_from("<Q", data, base + 8 * index)[0] + start
        shared.setdefault(label, []).append(name)
        labels[label] = name
    out = {"": ([], None, set(), [names for names in shared.values() if len(names) > 1])}
    for label, name in labels.items():
        straight, at, taken, branch = [], label, 0, None
        while at in code and len(straight) < 400:
            instruction = code[at]
            jump = re.match(r"b\t0x([0-9a-f]+)", instruction)
            if jump and taken < 16:
                taken += 1
                at = int(jump.group(1), 16)
                continue
            straight.append(instruction)
            if instruction.startswith("br\t"):
                branch = at
                break
            if instruction.startswith("ret"):
                break
            at += 4
        branches, seen, work = set(), set(), [label]
        while work:
            at = work.pop()
            while at in code and at not in seen and (at == label or at not in labels):
                seen.add(at)
                instruction = code[at]
                if instruction.startswith("br\t"):
                    branches.add(at)
                    break
                if instruction.startswith("ret"):
                    break
                target = re.search(r"\t0x([0-9a-f]+) <", instruction) if re.match(r"(b|b\.\w+|cbz|cbnz|tbz|tbnz)\t", instruction) else None
                if target:
                    work.append(int(target.group(1), 16))
                    if instruction.startswith("b\t"):
                        break
                at += 4
        out[name] = (straight, branch, branches, [])
    return out


def copied_dispatches(path):
    """The dispatches, a pre-index load of the next word, and those through a copy of pc (AQ195)."""
    code, _start = _code(path)
    ordered = [code[at] for at in sorted(code)]
    loads = [i for i, x in enumerate(ordered) if re.match(r"ldr\tw\d+, \[x\d+, #0x[0-9a-f]+\]!$", x)]
    copied = 0
    for i in loads:
        base = re.search(r"\[(x\d+),", ordered[i]).group(1)
        moved = re.match(r"mov\t(x\d+), x\d+$", ordered[i - 1])
        copied += 1 if moved and moved.group(1) == base else 0
    return len(loads), copied


def _dispatches(straight):
    """Whether a straight line's `br` is a dispatch: an index into a table of 8-byte handler addresses by a code
    (`add xA, xB, wN, uxtb #3` for the primary page's byte, `uxtw #3` for the extended page's top byte, `lsl #3` where
    asserts first hold the code to the table's size) among its last six instructions. A jump table's `br` indexes
    4-byte offsets, signed (`ldrsw ..., lsl #2`), and has none."""
    return any(re.match(r"add\tx\d+, x\d+, [wx]\d+, (uxt[bw]|lsl) #3$", i) for i in straight[-6:])


def check(found, exempt):
    """The violations of the rules, as lines; none when all hold. A row's dispatch is the `br` its straight-line path
    reaches, which must be a dispatch and which no other row's may share; a row whose straight line reaches none (a
    handler with loops of its own inline) needs one `br` among those it reaches at all that no other row reaches. No two
    rows may share a label, since they would share their dispatch."""
    problems = []
    for names in found.get("", ([], None, set(), []))[3]:
        problems.append(f"rows on one label, so on one dispatch: {', '.join(names)}")
    rows = {name: value for name, value in found.items() if name}
    by_branch, reached = {}, {}
    for name, (straight, branch, branches, _shared) in rows.items():
        if name in exempt or name == "step":
            continue
        if branch is not None:
            by_branch.setdefault(branch, []).append(name)
            if not _dispatches(straight):
                problems.append(f"{name}: its straight line's `br` is no dispatch (a jump table's?): " + " | ".join(straight[-6:]))
        for other in branches:
            reached.setdefault(other, set()).add(name)
    for branch, names in sorted(by_branch.items()):
        if len(names) > 1:
            problems.append(f"a dispatch shared by {len(names)} rows at 0x{branch:x}: {', '.join(names[:6])}{' ...' if len(names) > 6 else ''}")
    for name, (_straight, branch, branches, _shared) in rows.items():
        if name in exempt or name == "step" or branch is not None:
            continue
        if not any(reached[other] == {name} for other in branches):
            problems.append(f"{name}: its straight line reaches no dispatch, and none it reaches is its own")
    # The step row's count: a register bumped by one that the handler neither loads from memory nor stores to it,
    # whatever the base (sp, x29 or any other); a bump of a scratch it loaded (the dev build's bounds check of pc) is
    # not the count.
    step = rows["step"][0][:12]
    loaded = {re.match(r"ld\w*\t(x\d+)", i).group(1) for i in step if re.match(r"ld\w*\tx\d+, ", i)}
    stored = {r for i in step if re.match(r"st\w*\t", i) for r in re.findall(r"(x\d+)", i.split("[")[0])}
    counts = [re.match(r"add\t(x\d+),", i).group(1) for i in step if re.match(r"add\t(x\d+), \1, #0x1$", i)]
    if not any(r not in loaded and r not in stored for r in counts):
        problems.append("step: `steps` is not bumped in a register it neither loads nor stores: " + " | ".join(step[:8]))
    return problems


def self_test():
    """Each rule on handlers given, so no object decides whether the check works: the good shape passes, and each shape
    a rule refuses fails by that rule alone."""
    dispatch = ["ldr\tw28, [x21, #0x4]!", "add\tx8, x25, w28, uxtb #3", "ldr\tx8, [x8]", "br\tx8"]
    good = {"": ([], None, set(), []),
            "step": (["add\tx27, x27, #0x1", "ldr\tx8, [sp, #0x28]", "cmp\tx27, x8"] + dispatch, 0x10, {0x10}, []),
            "move": (["ldr\tx9, [x24]"] + dispatch, 0x20, {0x20}, []), "jump": (dispatch, 0x30, {0x30}, []),
            "slice": (["bl\t0x0"], None, {0x40, 0x20}, []), "call": ([], None, set(), [])}
    shapes = {
        "a shared dispatch": dict(good, jump=(dispatch, 0x20, {0x20}, [])),
        "loops reaching only shared ones": dict(good, slice=(["bl\t0x0"], None, {0x20}, [])),
        "the count through the stack": dict(good, step=(["ldr\tx8, [sp, #0x178]", "add\tx8, x8, #0x1", "str\tx8, [sp, #0x178]"] + dispatch, 0x10, {0x10}, [])),
        "the count through x29 (AQ197)": dict(good, step=(["ldur\tx8, [x29, #-0x18]", "add\tx8, x8, #0x1", "stur\tx8, [x29, #-0x18]"] + dispatch, 0x10, {0x10}, [])),
        "two rows on one label (AQ197)": dict(good, **{"": ([], None, set(), [["move", "jump"]])}),
        "a jump table's br (AQ197)": dict(good, move=(["ldrsw\tx8, [x9, x10, lsl #2]", "adr\tx9, 0x0", "add\tx8, x9, x8", "br\tx8"], 0x20, {0x20}, [])),
    }
    exempt = {"call"}
    held = not check(good, exempt)
    for name, shape in shapes.items():
        found = check(shape, exempt)
        if len(found) != 1:
            print(f"dispatch_check: self-test: {name}: {len(found)} problems, not 1")
            held = False
    print(f"dispatch_check: self-test {'passed' if held else 'FAILED'}: the good shape and {len(shapes)} refused")
    return held


def main(arguments):
    if "--self-test" in arguments:
        return 0 if self_test() else 1
    path, opcodes = arguments[0], arguments[1]
    kind = _run(["file", path])
    if "Mach-O" not in kind or "arm64" not in kind:
        print(f"dispatch_check: {path} is no Mach-O arm64 object, so nothing was checked: FAILED")
        return 1
    rows = primary_rows(opcodes)
    exempt = {name for name, is_exempt in rows if is_exempt}
    found = handlers(path, rows)
    problems = check(found, exempt)
    checked = sum(1 for name in found if name and name not in exempt)
    loads, copied = copied_dispatches(path)
    for problem in problems:
        print(f"dispatch_check: {problem}")
    print(f"dispatch_check: {checked} primary rows' handlers, each its own dispatch, and the step row's "
          f"count in a register: {'held' if not problems else 'NOT HELD'}; {copied} of {loads} dispatches through a copy "
          f"of pc (AQ195, not a rule)")
    return 0 if not problems and self_test() else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
