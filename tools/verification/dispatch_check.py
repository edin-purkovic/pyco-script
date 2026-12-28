#!/usr/bin/env python3
# tools/verification/dispatch_check.py: the computed-goto VM's dispatch as its object holds it (AQ194). Two rules,
# each a cause of AQ194's slowdown that no source line controls and the timed kernels alone would find a stage late:
# - **each primary row's handler ends in a dispatch of its own:** of the indirect `br`s its code reaches from its label
#   (every branch followed, up to a `br`, a `ret` or another row's label), one is reached by no other row. A shared
#   dispatch is one branch the predictor learns for every row (the compiler's tail merging, which CMakeLists.txt turns
#   off for vm.cpp). Rows whose body is a jump into shared code (a call, a call through a function value, which enters
#   by the call's own entry, a return, a trap, the jump table) are exempt, by their formats below.
# - **the step row keeps `steps` in a register:** its handler bumps a register by one and stores nothing to the
#   stack, so no body has taken the count's address (vm.cpp, at `steps`' declaration).
# - **_execute starts on a 64-byte boundary** (AQ340): its address in the object is 0 mod 64 and its section's alignment
#   at least 64, so the link keeps it; `--linked <binary>` holds the same of the symbol in a linked runner. Where the
#   link put it moved every handler's alignment at 10-2 with no handler's instruction changed.
# - **the helpers the call and return rows call start on 64-byte boundaries** (006-01-2c): `_release_counted`,
#   `_count_record` and `_walk_counts`, as vm.cpp's object is built (`-falign-functions=64`), in the object and in a
#   linked runner. 2b's window found calls_16 10% slower by `_release_counted`'s start alone (8 to 52 mod 64, the same
#   instructions).
# - **no row's code is read at run time** (AQ413): the object's text has no relocation to `_PAGES`, the table
#   `bytecode::code_of` loops over, which release left unfolded in each fixed method row.
# It prints a third figure and fails on none: the dispatches that load the next word through a copy of pc (AQ195), the
# register allocator's choice, which costs mandelbrot 13% and which no source line was found to move.
# It reads the object's disassembly (llvm-objdump) and the `_PRIMARY` table's words, the handlers' offsets in
# `_execute`, from a Mach-O arm64 object. Elsewhere it says it checked nothing and fails, so no platform passes
# unchecked.
# The object it reads must be the one its sources make now (08's R20 trial, AQ272): a copy that keeps a file's older
# time (macOS `cp`, `rsync -a`) changes a source with no compile run, and the check would read the last build's object.
# So every build that makes the object writes a stamp beside it (`--write-stamp`, tests/CMakeLists.txt): the object's
# sha256 and that of each file its depfile names. The check reads none but a stamped object whose files are all as
# stamped, and otherwise fails, naming the file.
# `--copied-most=N` makes the third figure a rule where it is given (release, 08's R20): more than N dispatches through
# a copy of pc fails, so a change that moves the allocator back (AQ272: 9 of 452 at dd85112, 245 of 465 at aefc7c7)
# fails before a cut rather than a kernel after a commit.
# Usage: python3 -I dispatch_check.py --stamp=<stamp> [--copied-most=N] <vm.cpp.o> <opcodes.inc>;
# --linked <binary> (the alignment alone, in a binary that links the VM); --write-stamp <vm.cpp.o> <stamp>; --self-test.
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile

# The mangled scope of the VM that charges (vm_compile_time.cpp), whose object the check reads too (007/06): the same
# rules but the step row's count, which its charges take the address of.
CHARGING = "vm12compile_time"
# The formats whose body is a `goto` into shared code (vm.cpp's PYCO_SCRIPT_VM_BODY_* of one line).
EXEMPT_FORMATS = {"switch_table", "call", "return_values", "trap"}
# _execute's start (the VM's -falign-functions=64 in CMakeLists.txt, AQ340): a cache line.
EXECUTE_ALIGNMENT = 64
# The out-of-line helpers whose place moved a kernel (006-01-2c), each held to EXECUTE_ALIGNMENT.
HELPERS = ("_release_counted", "_count_record", "_walk_counts")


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


def scope_of(path):
    """Which VM the object holds, by its `_execute`'s mangled scope: the run's `vm`, or the one that charges."""
    names = _run(["xcrun", "llvm-nm", path])
    return CHARGING if f"{CHARGING}L8_executeE" in names else "vm"


def _code(path):
    """_execute's instructions by address, and its start."""
    scope = scope_of(path)
    lines = _run(["xcrun", "llvm-objdump", "-d", "--no-show-raw-insn", path]).split("\n")
    first = next(i for i, line in enumerate(lines) if f"{scope}L8_executeE" in line and line.endswith(">:") and "cold" not in line)
    start = int(lines[first].split()[0], 16)
    code = {}
    for line in lines[first + 1:]:
        if line.endswith(">:"):
            break
        match = re.match(r"\s*([0-9a-f]+):\s+(.*)", line)
        if match:
            code[int(match.group(1), 16)] = match.group(2).strip()
    return code, start


def _section_alignment(path, address):
    """The alignment in bytes of the object's section that holds the address (`align 2^N` in otool's load commands)."""
    commands = _run(["otool", "-l", path]).split("\n")
    for index, line in enumerate(commands):
        if line.strip().startswith("sectname"):
            fields = dict(item.split()[:2] for item in commands[index:index + 8] if len(item.split()) >= 2)
            start, size = int(fields["addr"], 16), int(fields["size"], 16)
            if start <= address < start + size:
                return 1 << int(fields["align"].split("^")[1])
    raise SystemExit("dispatch_check: no section holds _execute")


def _linked_start(path):
    """_execute's address in a linked binary, or None when its symbol is not there."""
    match = re.search(r"^([0-9a-f]+) t \S*vmL8_executeE\S*$", _run(["xcrun", "llvm-nm", path]), re.M)
    return int(match.group(1), 16) if match else None


def alignment(start, section, linked):
    """The violations of _execute's alignment, as lines: its start in the object, its section's alignment, and, when a
    linked binary was given, its start there (None when that binary has no _execute)."""
    problems = []
    if start is not None and start % EXECUTE_ALIGNMENT:
        problems.append(f"_execute starts at 0x{start:x} in the object, {start % EXECUTE_ALIGNMENT} past a {EXECUTE_ALIGNMENT}-byte boundary (AQ340)")
    if section is not None and section < EXECUTE_ALIGNMENT:
        problems.append(f"_execute's section is aligned to {section} bytes, so the link may move it off {EXECUTE_ALIGNMENT} (AQ340)")
    if linked == "absent":
        problems.append("the linked binary holds no _execute, so its start was not checked (AQ340)")
    elif linked is not None and linked % EXECUTE_ALIGNMENT:
        problems.append(f"_execute starts at 0x{linked:x} in the linked binary, {linked % EXECUTE_ALIGNMENT} past a {EXECUTE_ALIGNMENT}-byte boundary (AQ340)")
    return problems


def helper_starts(path, scope="vm"):
    """Each helper's start, its internal-linkage symbol's address in the object or binary, or None when absent."""
    names = _run(["xcrun", "llvm-nm", path])
    starts = {}
    for name in HELPERS:
        match = re.search(rf"^([0-9a-f]+) t \S*{scope}L\d+{name}E\S*$", names, re.M)
        starts[name] = int(match.group(1), 16) if match else None
    return starts


def helper_alignment(starts):
    """The violations of the helpers' alignment, as lines: one absent, or one off a 64-byte boundary."""
    problems = []
    for name, start in starts.items():
        if start is None:
            problems.append(f"{name} is not there, so its start was not checked (006-01-2c)")
        elif start % EXECUTE_ALIGNMENT:
            problems.append(f"{name} starts at 0x{start:x}, {start % EXECUTE_ALIGNMENT} past a {EXECUTE_ALIGNMENT}-byte boundary (006-01-2c)")
    return problems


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


def pages_references(relocations):
    """The relocations in the object's text that name `_PAGES` (AQ413): a row's code compared at run time by a loop over
    the table, where `bytecode::CODE` folds it at compile time. `relocations` is `llvm-objdump -r`'s text."""
    return [line.strip() for line in relocations.split("\n") if "_PAGES" in line]


def _relocations(path):
    return _run(["xcrun", "llvm-objdump", "-r", path])


# The instructions that write no register of theirs but a load's or store's index base (AQ425): branches, compares and
# tests, stores, a prefetch.
_NO_DESTINATION = {"b", "bl", "br", "blr", "ret", "cbz", "cbnz", "tbz", "tbnz", "cmp", "cmn", "tst", "ccmp", "ccmn", "fcmp", "fcmpe", "prfm", "nop"}


def _register_number(name):
    """A general register's number, `x8` and `w8` alike; None for sp, xzr, wzr and a vector register."""
    found = re.match(r"[xw](\d+)$", name)
    return found.group(1) if found else None


def _writes(instruction, number):
    """Whether `instruction` writes the general register `number` by either name (AQ425): its destination, a pair
    load's second, or a pre- or post-indexed base."""
    mnemonic, _, operands = instruction.partition("\t")
    places = [place.strip() for place in re.split(r",(?![^\[]*\])", operands)] if operands else []
    written = []
    if places and mnemonic not in _NO_DESTINATION and not mnemonic.startswith(("b.", "st")):
        written.append(places[0])
        if mnemonic.startswith(("ldp", "ldnp", "ldxp", "ldaxp")) and len(places) > 1:
            written.append(places[1])
    base = re.search(r"\[(x\d+)[^\]]*\]!", operands) or re.search(r"\[(x\d+)\], #", operands)
    if base:
        written.append(base.group(1))
    return any(_register_number(place) == number for place in written)


def _dispatches(straight):
    """Whether a straight line's `br` is a dispatch: its register followed back through the line, through each `mov`
    that copies it, to its one load (`ldr xR, [xS]`), whose address is an index into a table of 8-byte handler
    addresses by a code (`add xS, xB, wN, uxtb #3` for the primary page's byte, `uxtw #3` for the extended page's top
    byte, `lsl #3` where asserts first hold the code to the table's size). The index may stand anywhere before the
    `br` in the line: the dev build moves registers between it and the load (006-02-1: store_frame, array_store and
    fixed_store, each its own `br`). Any other write of the register followed, by either of its names and in any
    destination place (a pair load's second, a pre- or post-indexed base), ends the walk unmatched (AQ425), so a jump
    table's `br`, which indexes 4-byte offsets, signed (`ldrsw ..., lsl #2`), and adds them to a base, is none. A
    dispatch two rows share is `check`'s to refuse, by its address."""
    if not straight or not straight[-1].startswith("br\t"):
        return False
    register = straight[-1].split("\t")[1].strip()
    loaded = False
    for instruction in reversed(straight[:-1]):
        copied = re.match(r"mov\t(x\d+), (x\d+)$", instruction)
        load = re.match(r"ldr\t(x\d+), \[(x\d+)\]$", instruction)
        index = re.match(r"add\t(x\d+), x\d+, [wx]\d+, (uxt[bw]|lsl) #3$", instruction)
        if copied and copied.group(1) == register:
            register = copied.group(2)
        elif load and load.group(1) == register and not loaded:
            register, loaded = load.group(2), True
        elif index and index.group(1) == register:
            return loaded
        elif _writes(instruction, _register_number(register)):
            return False
    return False


def check(found, exempt, charging=False):
    """The violations of the rules, as lines; none when all hold. A row's dispatch is the `br` its straight-line path
    reaches, which must be a dispatch and which no other row's may share; a row whose straight line reaches none (a
    handler with loops of its own inline) needs one `br` among those it reaches at all that no other row reaches. No two
    rows may share a label, since they would share their dispatch. `charging`: the VM that charges, whose charges are
    handed its count's address, so no rule keeps that count in a register."""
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
    if not charging and not any(r not in loaded and r not in stored for r in counts):
        problems.append("step: `steps` is not bumped in a register it neither loads nor stores: " + " | ".join(step[:8]))
    return problems



def _sha(path):
    with open(path, "rb") as opened:
        return hashlib.sha256(opened.read()).hexdigest()


def _dependencies(path):
    """The files the object's depfile (`<object>.d`, the compiler's -MD) names, each absolute."""
    text = open(path + ".d", encoding="utf-8").read().replace("\\\n", " ")
    names = re.split(r"(?<!\\)\s+", text.split(":", 1)[1].strip())
    return [name.replace("\\ ", " ") for name in names if name]


def write_stamp(path, stamp):
    """The object's sha256 and each dependency's, one `<sha256> <path>` a line, the object's first."""
    lines = [f"{_sha(path)} {path}"] + [f"{_sha(name)} {name}" for name in _dependencies(path)]
    with open(stamp, "w", encoding="utf-8") as out:
        out.write("\n".join(lines) + "\n")


def stale(path, stamp):
    """Why the object is not the one its files make now, or None: no stamp, another object, or a file changed."""
    if not os.path.exists(stamp):
        return f"no stamp {stamp}: the object's build wrote none"
    entries = [line.split(" ", 1) for line in open(stamp, encoding="utf-8").read().splitlines() if line]
    if not entries or entries[0][1] != path or entries[0][0] != _sha(path):
        return f"{path} is not the object the stamp's build made"
    for digest, name in entries[1:]:
        if not os.path.exists(name) or _sha(name) != digest:
            return f"{name} changed since the object was built, with no compile run since (a copy that kept an older time?)"
    return None


def _stamp_test():
    """A stamp taken, then: unchanged, held; a source changed with its time kept, refused; no stamp, refused."""
    with tempfile.TemporaryDirectory() as directory:
        source, header, path, stamp = (os.path.join(directory, name) for name in ("vm.cpp", "vm.h", "vm.cpp.o", "stamp"))
        for name, text in ((source, "a"), (header, "b"), (path, "object")):
            open(name, "w").write(text)
        open(path + ".d", "w").write(f"vm.cpp.o: \\\n  {source} \\\n  {header}\n")
        write_stamp(path, stamp)
        held = stale(path, stamp) is None
        kept = os.stat(header)
        open(header, "w").write("c")
        os.utime(header, ns=(kept.st_atime_ns, kept.st_mtime_ns))
        held = held and stale(path, stamp) is not None and stale(path, stamp + "-none") is not None
    return held


def _alignment_test():
    """_execute's alignment: held at 0 mod 64 in a section of 64 or more; each of the start in the object, the section,
    the start in a linked binary (10-2's 0x10004bae8) and a binary with no _execute refused alone."""
    held = not alignment(0x5c0, 64, 0x10004bac0) and not alignment(0x5c0, 128, None)
    for shape in ((0x594, 64, 0x10004bac0), (0x5c0, 4, 0x10004bac0), (0x5c0, 64, 0x10004bae8), (0x5c0, 64, "absent")):
        held = held and len(alignment(*shape)) == 1
    # The helpers: all three on 64 held; one at 8 mod 64 (2b's _release_counted, 0x10005e534 is 52) or absent refused.
    held = held and not helper_alignment({name: 0x40 * (index + 1) for index, name in enumerate(HELPERS)})
    for planted in ({HELPERS[0]: 0x10005e534, HELPERS[1]: 0x40, HELPERS[2]: 0x80}, {HELPERS[0]: 0x40, HELPERS[1]: None, HELPERS[2]: 0x80}):
        held = held and len(helper_alignment(planted)) == 1
    return held


def self_test():
    """Each rule on handlers given, so no object decides whether the check works: the good shape passes, and each shape
    a rule refuses fails by that rule alone."""
    dispatch = ["ldr\tw28, [x21, #0x4]!", "add\tx8, x25, w28, uxtb #3", "ldr\tx8, [x8]", "br\tx8"]
    moved = ["ldr\tw28, [x21, #0x4]!", "add\tx8, x25, w28, uxtb #3", "mov\tx24, x22", "mov\tx22, x26", "mov\tx26, x23", "mov\tx23, x9",
             "ldr\tx8, [x8]", "br\tx8"]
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
        # The dev build's shape (006-02-1), its index before registers moved and its load, shared by two rows.
        "a moved-register dispatch two rows share": dict(good, move=(moved, 0x20, {0x20}, []), jump=(moved, 0x20, {0x20}, [])),
        # A load whose address was written again after the index: no dispatch.
        "an index overwritten before its load": dict(good, move=(["add\tx8, x25, w28, uxtb #3", "ldr\tx8, [x9, #0x10]", "ldr\tx8, [x8]", "br\tx8"], 0x20, {0x20}, [])),
        # AQ425: the register followed written by its w name, as a pair load's second, and the loaded address by its w
        # name, each between the index and the `br`.
        "an index rewritten by its w name (AQ425)": dict(good, move=(["add\tx8, x25, w28, uxtb #3", "ldr\tw8, [x9, #0x8]", "ldr\tx8, [x8]", "br\tx8"], 0x20, {0x20}, [])),
        "an index rewritten as a pair's second (AQ425)": dict(good, move=(["add\tx8, x25, w28, uxtb #3", "ldp\tx9, x8, [sp, #0x10]", "ldr\tx8, [x8]", "br\tx8"], 0x20, {0x20}, [])),
        "a loaded address rewritten by its w name (AQ425)": dict(good, move=(["add\tx8, x25, w28, uxtb #3", "ldr\tx8, [x8]", "mov\tw8, w9", "br\tx8"], 0x20, {0x20}, [])),
        "an index's base written back (AQ425)": dict(good, move=(["add\tx8, x25, w28, uxtb #3", "ldr\tw9, [x8, #0x4]!", "ldr\tx8, [x8]", "br\tx8"], 0x20, {0x20}, [])),
    }
    # A copy whose source is written after the copy is no write of the register followed (AQ425's held case).
    if check(dict(good, move=(["add\tx9, x25, w28, uxtb #3", "mov\tx8, x9", "mov\tx9, x22", "ldr\tx8, [x8]", "br\tx8"], 0x20, {0x20}, [])), {"call"}):
        print("dispatch_check: self-test: a dispatch through a copy whose source was written after the copy was refused (AQ425)")
        return False
    # The dev build's shape alone in its own row is a dispatch.
    if check(dict(good, move=(moved, 0x20, {0x20}, [])), {"call"}):
        print("dispatch_check: self-test: the dev build's dispatch, its registers moved after its index, was refused (006-02-1)")
        return False
    exempt = {"call"}
    held = not check(good, exempt)
    if not _stamp_test():
        print("dispatch_check: self-test: the stamp did not hold an unchanged object and refuse a changed file")
        held = False
    if not _alignment_test():
        print("dispatch_check: self-test: _execute's alignment was not held at 64, or a start or section off it not refused")
        held = False
    planted = "RELOCATION RECORDS FOR [__text]:\n0000000000000124 ARM64_RELOC_PAGE21 __ZN11pyco_script8bytecodeL6_PAGESE\n0000000000000200 ARM64_RELOC_BRANCH26 _memcpy\n"
    if pages_references(planted) != ["0000000000000124 ARM64_RELOC_PAGE21 __ZN11pyco_script8bytecodeL6_PAGESE"] or pages_references("0000000000000200 ARM64_RELOC_BRANCH26 _memcpy\n"):
        print("dispatch_check: self-test: a relocation to `_PAGES` was not found, or one to another symbol was (AQ413)")
        held = False
    for name, shape in shapes.items():
        found = check(shape, exempt)
        if len(found) != 1:
            print(f"dispatch_check: self-test: {name}: {len(found)} problems, not 1")
            held = False
    print(f"dispatch_check: self-test {'passed' if held else 'FAILED'}: the good shape and {len(shapes)} refused, the stamp and _execute's alignment")
    return held


def main(arguments):
    if "--self-test" in arguments:
        return 0 if self_test() else 1
    if arguments[:1] == ["--write-stamp"]:
        write_stamp(arguments[1], arguments[2])
        return 0
    if arguments[:1] == ["--linked"]:
        kind = _run(["file", arguments[1]])
        if "Mach-O" not in kind or "arm64" not in kind:
            print(f"dispatch_check: {arguments[1]} is no Mach-O arm64 binary, so nothing was checked: FAILED")
            return 1
        start = _linked_start(arguments[1])
        problems = alignment(None, None, "absent" if start is None else start) + helper_alignment(helper_starts(arguments[1]))
        for problem in problems:
            print(f"dispatch_check: {problem}")
        print(f"dispatch_check: _execute in {os.path.basename(arguments[1])} at {'none' if start is None else hex(start)}: "
              f"{'held' if not problems else 'NOT HELD'} ({EXECUTE_ALIGNMENT}-byte boundary, AQ340)")
        return 0 if not problems and self_test() else 1
    stamps = [argument[len("--stamp="):] for argument in arguments if argument.startswith("--stamp=")]
    bounds = [int(argument[len("--copied-most="):]) for argument in arguments if argument.startswith("--copied-most=")]
    arguments = [argument for argument in arguments if not argument.startswith(("--stamp=", "--copied-most="))]
    path, opcodes = arguments[0], arguments[1]
    why = stale(path, stamps[0]) if stamps else "no --stamp given: the object's build is not known to have run"
    if why:
        print(f"dispatch_check: {why}; nothing was checked: FAILED")
        return 1
    kind = _run(["file", path])
    if "Mach-O" not in kind or "arm64" not in kind:
        print(f"dispatch_check: {path} is no Mach-O arm64 object, so nothing was checked: FAILED")
        return 1
    rows = primary_rows(opcodes)
    exempt = {name for name, is_exempt in rows if is_exempt}
    found = handlers(path, rows)
    scope = scope_of(path)
    problems = check(found, exempt, scope == CHARGING)
    _code_found, start = _code(path)
    problems += alignment(start, _section_alignment(path, start), None)
    problems += helper_alignment(helper_starts(path, scope))
    pages = pages_references(_relocations(path))
    if pages:
        problems.append(f"{len(pages)} relocations to `_PAGES`, a row's code read at run time (AQ413): first {pages[0]}")
    checked = sum(1 for name in found if name and name not in exempt)
    loads, copied = copied_dispatches(path)
    if bounds and copied > bounds[0]:
        problems.append(f"{copied} of {loads} dispatches through a copy of pc, past the bound {bounds[0]} (08 R20)")
    for problem in problems:
        print(f"dispatch_check: {problem}")
    print(f"dispatch_check: {'the VM that charges: ' if scope == CHARGING else ''}{checked} primary rows' handlers, each its own dispatch, "
          f"{'' if scope == CHARGING else "the step row's count in a register, "}and _execute at 0x{start:x}, its section {_section_alignment(path, start)}-aligned: "
          f"{'held' if not problems else 'NOT HELD'}; {copied} of {loads} dispatches through a copy "
          f"of pc (AQ195, {'at most ' + str(bounds[0]) + ', a rule' if bounds else 'not a rule'})")
    return 0 if not problems and self_test() else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
