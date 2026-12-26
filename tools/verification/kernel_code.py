#!/usr/bin/env python3
# tools/verification/kernel_code.py: whether a kernel's code is the base's (006-01-2c, the auditor's ruling of 08:25;
# CLAUDE.md, the user's amendment of 2026-11-22). A window judges a kernel past its bound by its code: its bytecode,
# by each commit's own kernel listing, and the VM's machine code for the rows it runs, by each commit's release
# `vm.cpp.o`.
# - **The unit is the exported kernel, not its file (AQ404):** the rows of the kernel function's inner loops
#   (handler_rows.function_rows) and, through each `call` and `call_function` on its way, the whole body of every
#   function it reaches (a `call_function` reaches each function a `function_make` on that way names, to a fixpoint);
#   calls_1 is its loop's rows and slots_1's body, so counted.pyco's calls_through, in the same file, does not judge it.
# - **The bytecode (AQ406):** every function the kernel reaches, in both listings, the same set by name, each
#   compared line for line (its header, slots, constants, tables and instructions), apart from function, record and
#   constant numbers and a source position; a row gained or lost is a difference.
# - **A row's region:** from its label in the `_PRIMARY` or `_EXTENDED` table to the next label of any row in address
#   order, so its slow paths are in it (handler_check.py's straight line holds the hot path alone), its trailing
#   `nop`s dropped; `PRE`, the code before the first label. Compared strictly (AQ405): every number as written but
#   pc-relative ones; `identical but for native stack slots` where every difference is an offset off sp or x29 under
#   one consistent map, one for all of `_execute`'s rows, since it has one frame, and one for each routine (AQ408).
# - **A branch (AQ408):** to its own region as `R+n`; out of it as the region it reaches, `OUT:<row>+n` or `PRE+n`,
#   which is then compared too, to a closure, and listed as reached by a branch; to another symbol as `SYM:<name>+n`,
#   and a `b` or `bl` by its relocation's symbol, each such symbol compared as a routine.
# - **Data (AQ409):** an instruction's page and offset relocations (PAGE21, PAGEOFF12 and their GOT forms) written
#   after it: the dispatch tables and every named symbol by name, a jump table by its size, any other local label (a
#   constant pool's, a string's) by its section, length and bytes, read from the object's Mach-O symbols.
# - **A routine a region calls (AQ407):** each `bl`'s target, by the symbol its relocation names (in an object file
#   the instruction holds its own address), found in each commit's static library, in the caller's own member first
#   and else in the one member that defines it, compared by its instructions, and every routine it calls in turn, to
#   a closure across members; a symbol the library does not define (`bzero`, `memcpy`) is named as the system's,
#   which the toolchain's line covers.
# - **The run's side and the trap path:** `_execute` is walked from the kernel's rows by fall-through and direct
#   branches (a `br` is a dispatch; a jump table read is refused). The trap reporter's entry, the straight line that
#   calls `bytecode::trap_of`, is found in both objects; what is reachable only through it is listed as the trap
#   path and does not decide, since a run that reaches it has failed and gives no figure.
# - **The hit count:** what differs on the run's side is counted in a launch of the kernel's case in each commit's
#   runner (`--runners`), a breakpoint at its one address that continues; none executed in either, with `_execute`'s
#   control hit (and `_release_counted`'s for a kernel with counted slots), it is listed and does not decide. A
#   routine one commit's library lacks is counted in the runner that has it (AQ645).
# - **It prints,** for each kernel, its verdict (`identical`, `identical but for native stack slots` or `NOT
#   IDENTICAL`), the bytecode's line, each row's verdict and its start mod 64 in `_execute` in both objects, and each
#   routine's verdict.
# Usage: python3 -I kernel_code.py --lldb=<lldb> <base kernel listing> <base benchmarks directory> <base vm.cpp.o>
#        <base opcodes.inc> <base libpyco_script.a> <cut kernel listing> <cut benchmarks directory> <cut vm.cpp.o>
#        <cut opcodes.inc> <cut libpyco_script.a> [kernel ...] [--runners=<base runner>,<cut runner>]; --self-test.
#        With --runners (each a release pyco-script-benchmark-tests), what differs on the run's side is counted by a
#        launch of the kernel's case in each, under lldb: a heavy, results-only run, through the gate, never beside a
#        timed one.
import bisect
import difflib
import glob
import hashlib
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dispatch_check  # noqa: E402
import handler_check  # noqa: E402
import handler_rows  # noqa: E402


_BRANCH = re.compile(r"^(b|bl|b\.\w+|cbz|cbnz|tbz|tbnz)\s")
_CALL = "ARM64_RELOC_BRANCH26"


def _normal(instruction, start=None, end=None, target=None, outside=None, data=()):
    """An instruction compared strictly (AQ405): a `b`/`bl` by the symbol its relocation names (`target`); a branch's
    target relative to its region (`R+n`), and past it as `outside` writes it (`OUT:<row>+n`, `PRE+n`,
    `SYM:<symbol>+n`; AQ408), else `OUT`; an `adr`/`adrp` page written `A`; each data relocation the instruction holds
    written after it as `data` describes it (AQ409); every other number, an immediate, a field's offset, a stack
    slot, kept as it is."""
    text = instruction.split(";")[0].strip()
    if target is not None and re.match(r"^bl?\s", text):
        return text.split()[0] + "\t" + target
    suffix = "".join(f" @{described}" for described in data)
    if re.match(r"^adrp?\s", text):
        return re.sub(r"0x[0-9a-f]+", "A", re.sub(r"\s*<[^>]*>$", "", text)) + suffix
    if _BRANCH.match(text):
        text = re.sub(r"\s*<[^>]*>$", "", text)

        # The target is the last operand alone: `tbnz w8, #0x13, <target>`'s bit number is a number as written.
        match = re.search(r"0x[0-9a-f]+$", text)
        if match is None:
            return text + suffix
        value = int(match.group(0), 16)
        if start is not None and start <= value < end:
            place = f"R+{value - start}"
        else:
            place = outside(value) if outside is not None else "OUT"
        return text[:match.start()] + place + suffix
    return text + suffix


_OBJECTS = {}
_LIBRARIES = {}
_FILES = {}
_RELOCATIONS = {}
_DATA = {}
VM_MEMBER = "vm.cpp.o"


def _object(path, member=None):
    """An object's bytes, its sections [(segment, section, address, size, file offset, zero-filled)] and its symbols
    defined in a section [(address, name, section number)] in address order, every local label included, read from
    its Mach-O header; from the file, or from an archive's member (`ar p`). Its relocations, by section number
    [(address, kind, extern, target name or section number)], go to `_RELOCATIONS` (AQ412)."""
    if (path, member) not in _FILES:
        data = open(path, "rb").read() if member is None else subprocess.run(["ar", "p", path, member], capture_output=True).stdout
        if len(data) < 32 or struct.unpack_from("<I", data, 0)[0] != 0xFEEDFACF:
            raise SystemExit(f"kernel_code: {path}{'(' + member + ')' if member else ''} is no 64-bit Mach-O object")
        commands = struct.unpack_from("<I", data, 16)[0]
        offset, sections, symbols, names, raw = 32, [], [], [], []
        for _ in range(commands):
            command, size = struct.unpack_from("<II", data, offset)
            if command == 0x19:  # LC_SEGMENT_64: its sections follow its 72 bytes, 80 each
                at = offset + 72
                for _ in range(struct.unpack_from("<I", data, offset + 64)[0]):
                    name, segment = data[at:at + 16].rstrip(b"\0").decode(), data[at + 16:at + 32].rstrip(b"\0").decode()
                    address, length, place = struct.unpack_from("<QQI", data, at + 32)
                    first, count, flags = struct.unpack_from("<III", data, at + 56)
                    sections.append((segment, name, address, length, place, flags & 0xFF in (0x1, 0xC, 0x12)))
                    raw.append((first, count))
                    at += 80
            elif command == 0x2:  # LC_SYMTAB: every entry's name by its index, for the relocations
                table, count, strings = struct.unpack_from("<III", data, offset + 8)
                for index in range(count):
                    name_at, kind, section, _, value = struct.unpack_from("<IBBHQ", data, table + 16 * index)
                    name = data[strings + name_at:data.index(b"\0", strings + name_at)].decode()
                    names.append(name)
                    if not kind & 0xE0 and kind & 0x0E == 0x0E:  # not a debugging entry, and defined in a section
                        symbols.append((value, name, section))
            offset += size
        relocations = {}
        for number, (first, count) in enumerate(raw, 1):
            for index in range(count):
                place, packed = struct.unpack_from("<iI", data, first + 8 * index)
                target, extern, kind = packed & 0xFFFFFF, (packed >> 27) & 1, packed >> 28
                relocations.setdefault(number, []).append((sections[number - 1][2] + place, kind, extern, names[target] if extern else target))
        _RELOCATIONS[(path, member)] = relocations
        _FILES[(path, member)] = (data, sections, sorted(symbols))
    return _FILES[(path, member)]


def data_definitions(library):
    """Every symbol a static library's members define, code or data, {name: [member]}."""
    if library not in _DATA:
        found = {}
        names = subprocess.run(["xcrun", "llvm-nm", "-A", "--defined-only", library], capture_output=True, text=True).stdout
        for line in names.split("\n"):
            match = re.match(r"^.*:([^:]+): [0-9a-f]+ [A-Za-z] (\S+)$", line)
            if match:
                found.setdefault(match.group(2), []).append(match.group(1))
        _DATA[library] = found
    return _DATA[library]


def _symbol_at(path, member, address):
    """`SYM:<symbol>+n` for the code address, by the symbol at or before it in its section."""
    _, sections, symbols = _object(path, member)
    holders = [(value, not name.startswith("l"), name) for value, name, section in symbols if value <= address and sections[section - 1][1] == "__text"]
    if not holders:
        return f"SYM:?+{address}"
    value, _, name = max(holders)  # at one address, a function's name before its section's label (`ltmp0`)
    return f"SYM:{name}+{address - value}"


_RELOCATION_KINDS = {0: "UNSIGNED", 1: "SUBTRACTOR", 2: "BRANCH26", 3: "PAGE21", 4: "PAGEOFF12", 5: "GOT_LOAD_PAGE21",
                     6: "GOT_LOAD_PAGEOFF12", 7: "POINTER_TO_GOT", 10: "ADDEND"}


def describe(path, member, name, addend, library=None, path_seen=()):
    """A data relocation's target (AQ409, AQ412): the VM's dispatch tables by name, since their contents are the
    handlers' places; a jump table by its size, its entries being block offsets; code by its name; any other data
    the object defines, a local label or a named table alike, by its section, length and bytes, with each relocation
    inside it by its offset, kind and target (a section-relative one refused); data the object does not define, in
    the library's one member that defines it (in more than one, refused), else the system's, by name. A refusal
    reads `REFUSED`, which no comparison passes. Code taken by its address reads `CODE:<name>` and joins the routines
    compared (AQ415); a table's relocations are described to any depth, a name met again on its own path reading as
    `CYCLE:<name>`."""
    if name in path_seen:
        return f"CYCLE:{name}"
    plus = f"+{addend}" if addend else ""
    if re.search(r"(_PRIMARY|_EXTENDED)$", name):
        return name + plus
    data, sections, symbols = _object(path, member)
    found = [(value, section) for value, label, section in symbols if label == name]
    if not found:
        members = data_definitions(library).get(name, []) if library else []
        if len(members) > 1:
            return f"REFUSED: {name} is defined in {len(members)} members"
        if members:
            return describe(library, members[0], name, addend, library, path_seen)
        return f"{name}{plus} (the system's)"
    value, number = found[0]
    _, section, address, length, place, zero = sections[number - 1]
    if section == "__text":
        return f"CODE:{name}{plus}"
    end = min([other for other, _, inside in symbols if inside == number and other > value] + [address + length])
    if name.startswith("lJTI"):
        return f"jump table, {end - value} bytes{plus}"
    if zero:
        return f"{section}, {end - value} zero bytes{plus}"
    blob = data[place + value - address:place + end - address]
    inside = []
    for at, kind, extern, target in sorted(_RELOCATIONS.get((path, member), {}).get(number, [])):
        if value <= at < end:
            if not extern:
                return f"REFUSED: {name} holds a section-relative relocation at +{at - value}"
            shown = describe(path, member, target, 0, library, path_seen + (name,))
            inside.append(f"+{at - value} {_RELOCATION_KINDS.get(kind, kind)} {shown}")
    held = f" [{'; '.join(inside)}]" if inside else ""
    return f"{section}, {len(blob)} bytes {hashlib.sha256(blob).hexdigest()[:16]}{held}{plus}"


def disassembly(path, symbol, member=None):
    """A symbol's code, [(address, instruction, its `b`/`bl` relocation's symbol or None, its data relocations as
    [(name, addend)])], in an object, or in an archive's `member`; None when it defines no code of that name. Read by
    its name, since a symbol at the section's start is listed under the section's own label. In an object file a
    branch's or a page's target is in its relocation alone, the instruction holding its own address or 0."""
    if (path, symbol, member) not in _OBJECTS:
        lines, current, addend = [], None, 0
        command = ["xcrun", "llvm-objdump", "-d", "-r", "--no-show-raw-insn", "--disassemble-symbols=" + symbol, path]
        for line in subprocess.run(command, capture_output=True, text=True).stdout.split("\n"):
            header = re.match(r"^.*\(([^()]+)\):\s+file format", line)
            relocation = re.match(r"^\s+([0-9a-f]+):\s+(ARM64_RELOC_\w+)\s+(\S+)", line)
            instruction = re.match(r"^\s*([0-9a-f]+):\s+(.*)$", line)
            if header:
                current = header.group(1)
            elif current != member:
                continue
            elif relocation:
                if not lines or lines[-1][0] != int(relocation.group(1), 16):
                    raise SystemExit(f"kernel_code: a relocation at {relocation.group(1)} follows no instruction there")
                at, text, called, data = lines[-1]
                if relocation.group(2) == "ARM64_RELOC_ADDEND":
                    addend = int(relocation.group(3), 16)
                elif relocation.group(2) == _CALL:
                    lines[-1] = (at, text, relocation.group(3), data)
                else:
                    lines[-1] = (at, text, called, data + [(relocation.group(3), addend)])
                    addend = 0
            elif instruction:
                lines.append((int(instruction.group(1), 16), instruction.group(2).strip(), None, []))
        _OBJECTS[(path, symbol, member)] = lines or None
    return _OBJECTS[(path, symbol, member)]


def definitions(library):
    """The code a static library defines, {symbol: [member]}."""
    if library not in _LIBRARIES:
        found = {}
        names = subprocess.run(["xcrun", "llvm-nm", "-A", "--defined-only", library], capture_output=True, text=True).stdout
        for line in names.split("\n"):
            match = re.match(r"^.*:([^:]+): [0-9a-f]+ [tT] (\S+)$", line)
            if match:
                found.setdefault(match.group(2), []).append(match.group(1))
        _LIBRARIES[library] = found
    return _LIBRARIES[library]


def routine(library, symbol, near):
    """A routine's member and its normalised instructions, from the caller's member `near` when that defines it, else
    from the one member that does: (None, None) when the library defines no code of that name, (member, None) when
    more than one member does and none is the caller's."""
    members = definitions(library).get(symbol, []) if library else []
    if not members:
        return None, None
    member = near if near in members else (members[0] if len(members) == 1 else None)
    lines = disassembly(library, symbol, member) if member is not None else None
    if lines is None:
        return member or "+".join(members), None
    start, end = lines[0][0], lines[-1][0] + 4
    instructions = [_normal(text, start, end, target, lambda value: _symbol_at(library, member, value), [describe(library, member, *pair, library) for pair in data])
                    for _, text, target, data in lines]
    while instructions and instructions[-1] == "nop":  # the padding to the next function's 64-byte start (2c)
        instructions.pop()
    return member, instructions


def functions(text):
    """Each listed function's instructions, {name: [(offset, opcode, operands)]}, every file's together."""
    found = {}
    for block in text.split("==== ")[1:]:
        for function in re.split(r"^function \d+ ", block, flags=re.M)[1:]:
            name = function.split(" ", 1)[0]
            matches = (re.match(r"\s+(\d+)\s+(\w+)(.*)", line) for line in function.split("\n")[1:])
            found[name] = [(int(m.group(1)), m.group(2), m.group(3)) for m in matches if m]
    return found


def reached(listed, kernel):
    """The functions a kernel reaches, itself first: each a `call` names, and where a `call_function` is, each a
    `function_make` names, to a fixpoint. None when the listing has no such function."""
    if kernel not in listed:
        return None
    order, grown = [kernel], True
    while grown:
        grown, made, through = False, set(), False
        for name in order:
            for _, opcode, operands in listed[name]:
                match = re.search(r"function \d+ (\w+)", operands)
                if opcode.startswith("function_make") and match:
                    made.add(match.group(1))
                through = through or opcode == "call_function"
        for name in list(order):
            called = [re.match(r"\s*\d+ (\w+)", operands).group(1) for _, opcode, operands in listed[name] if opcode == "call" and re.match(r"\s*\d+ (\w+)", operands)]
            for callee in called + (sorted(made) if through else []):
                if callee in listed and callee not in order:
                    order.append(callee)
                    grown = True
    return order


def kernel_rows(listed, kernel):
    """The rows a kernel runs: its own inner loops' (all of it when it has no loop), then the whole body of every
    function it reaches."""
    order = reached(listed, kernel)
    if order is None:
        return None
    rows = set(handler_rows.function_rows(listed[kernel]))
    for name in order[1:]:
        rows |= {opcode for _, opcode, _ in listed[name]}
    return rows


def _listing_alone(text):
    """The listing without lldb's own lines, which name each tree's path and may fall anywhere in the program's output:
    its commands, `Process <pid> launched|exited|stopped`, `Current executable set to`."""
    own = re.compile(r"^(\(lldb\) |Process \d+ (launched|exited|stopped|resuming)|Current executable set to )")
    return "\n".join(line for line in text.split("\n") if not own.match(line))


def _bytecode_line(line):
    """A listing's line with what renumbers between commits written `N`: a function's, a record's and a constant's
    number, and `call`'s function number; a source position dropped."""
    line = re.sub(r" @\d+:\d+", "", line.rstrip())
    line = re.sub(r"^(\s+\d+\s+call )\d+", r"\1N", line)
    return re.sub(r"\b(function|record|constant) \d+", r"\1 N", line)


def blocks(text):
    """Each listed function's lines, its header after its number included, normalised, {name: [line]}."""
    found = {}
    for block in text.split("==== ")[1:]:
        for function in re.split(r"^function \d+ ", block, flags=re.M)[1:]:
            lines = [_bytecode_line(line) for line in function.split("\n") if line.strip()]
            found[function.split(" ", 1)[0]] = lines
    return found


def bytecode_difference(base_text, cut_text, kernel):
    """None when the kernel's bytecode is the base's in every function it reaches, else a line naming the first
    difference (AQ406)."""
    base_listed, cut_listed = functions(base_text), functions(cut_text)
    base_order, cut_order = reached(base_listed, kernel), reached(cut_listed, kernel)
    if base_order is None or cut_order is None:
        return f"no such function in the {'base' if base_order is None else 'cut'}'s listing"
    if sorted(base_order) != sorted(cut_order):
        return f"reaches {', '.join(sorted(base_order))} against {', '.join(sorted(cut_order))}"
    base_blocks, cut_blocks = blocks(base_text), blocks(cut_text)
    for name in base_order:
        difference = first_difference(base_blocks[name], cut_blocks[name])
        if difference is not None:
            return f"function {name}, {difference.replace('instruction', 'line', 1)}"
    return None


_SLOT = re.compile(r"(\[(?:sp|x29), #|\b(?:sp|x29), #)(-?0x[0-9a-f]+|-?\d+)")


def stack_map(base, cut, frame=None):
    """When the two lists differ only in native stack offsets, off sp or the frame pointer x29, under one
    consistent map, the map of the offsets they hold {base: cut} (an x29 offset written `x29:<offset>`); else None
    (AQ405: the entry inline renumbered `_execute`'s native frame, its slots off sp and off x29 alike). Given `frame`,
    the map already read for the same native frame, every offset must agree with it too, and `frame` gains this
    list's (AQ408: `_execute` has one frame, so its rows share one map)."""
    if len(base) != len(cut):
        return None
    shared = dict(frame or {})
    own = {}
    for left, right in zip(base, cut):
        if left == right:
            continue
        if _SLOT.sub(r"\1S", left) != _SLOT.sub(r"\1S", right):
            return None
        for (left_base, a), (right_base, b) in zip(_SLOT.findall(left), _SLOT.findall(right)):
            if "x29" in left_base:
                a, b = "x29:" + a, "x29:" + b
            if shared.setdefault(a, b) != b:
                return None
            own[a] = b
    if frame is not None:
        frame.update(own)
    return own


def first_difference(base, cut):
    """None when the two lists of instructions are alike, else a line naming the first place they differ."""
    for index, (left, right) in enumerate(zip(base, cut)):
        if left != right:
            return f"instruction {index}: `{left}` against `{right}`"
    if len(base) != len(cut):
        return f"{len(base)} instructions against {len(cut)}"
    return None


def _called(instructions):
    """The symbols the instructions' `b`s and `bl`s name, and the symbols a branch out of its code reaches."""
    found = set()
    for instruction in instructions:
        match = re.match(r"bl?\t(\S+)$", instruction)
        if match and not re.match(r"^(A|R\+|OUT|PRE\+|SYM:)", match.group(1)):
            found.add(match.group(1))
        found |= set(re.findall(r"SYM:([^+\s]+)\+\d+", instruction))
        found |= set(re.findall(r"CODE:([^+\s;\]]+)", instruction))
    return found


def _reached(instructions):
    """The regions of `_execute` a branch out of the instructions reaches (AQ408): rows, and `PRE`."""
    return set(re.findall(r"OUT:(\w+)\+\d+", " ".join(instructions))) | ({"PRE"} if re.search(r"\bPRE\+\d+", " ".join(instructions)) else set())


def compare(rows, base, cut, base_library, cut_library, named=None, exclude=frozenset()):
    """Each row's line and the routines' lines, the verdict first, and whether the code is the base's: identical, or
    identical but for native stack slots. The rows are the kernel's and, to a closure, every region of `_execute` a
    branch out of one reaches (AQ408), their stack slots under one map, `_execute`'s frame; a row not `named` (by
    default the rows given) is listed as reached. A routine in `exclude` is not judged again. It gives the lines,
    whether the code is the base's, and the routines it judged."""
    named = rows if named is None else named
    lines, alike, called, slots_only, via, differing = [], True, set(), True, {}, []
    frame, todo, seen = {}, sorted(rows), set(rows)
    while todo:
        row = todo.pop(0)
        how = "" if row in named else " (reached)"
        if row not in base or row not in cut:
            lines.append(f"  {row}{how}: {'new in the cut' if row not in base else 'gone from the cut'}")
            alike = slots_only = False
            differing.append(("fixed", row, None, len(lines) - 1))
            continue
        (left, left_start), (right, right_start) = base[row], cut[row]
        difference = first_difference(left, right)
        refusal = next((instruction for instruction in left + right if "REFUSED" in instruction), None)
        if refusal is not None:
            lines.append(f"  {row}{how}: REFUSED, {refusal}")
            alike = slots_only = False
            differing.append(("fixed", row, None, len(lines) - 1))
            continue
        slots = stack_map(left, right, frame) if difference is not None else None
        verdict = "identical" if difference is None else (f"identical but for native stack slots {slots}" if slots is not None else "DIFFERS, " + difference)
        alike = alike and difference is None
        slots_only = slots_only and (difference is None or slots is not None)
        lines.append(f"  {row}{how}: {verdict}; starts mod 64: base {left_start % 64}, cut {right_start % 64}")
        if difference is not None and slots is None:
            differing.append(("region", row, (left, right, frame), len(lines) - 1))
        for symbol in _called(left + right):
            via.setdefault((symbol, VM_MEMBER), row)
            called.add((symbol, VM_MEMBER))
        for other in sorted(_reached(left + right) - seen):
            seen.add(other)
            todo.append(other)
    # Every routine the rows call, and every routine those call, to a closure across the library's members (AQ407);
    # each callee looked for in its caller's member first.
    done = set()
    while called - done:
        symbol, near = sorted(called - done)[0]
        done.add((symbol, near))
        if symbol in exclude:
            continue
        (left_member, left), (right_member, right) = routine(base_library, symbol, near), routine(cut_library, symbol, near)
        if left_member is None and right_member is None:
            if f"  routine {symbol[:80]}: the system's, the library defines none" not in lines:
                lines.append(f"  routine {symbol[:80]}: the system's, the library defines none")
            continue
        refusal = next((instruction for instruction in (left or []) + (right or []) if "REFUSED" in instruction), None)
        if refusal is not None:
            lines.append(f"  routine {symbol[:80]}: REFUSED, {refusal}")
            alike = slots_only = False
            differing.append(("fixed", symbol, None, len(lines) - 1))
            continue
        # A routine one library lacks stands on the other's side alone (AQ645), so its side's runner alone can run it.
        alone = "cut" if left_member is None and right is not None else ("base" if right_member is None and left is not None else None)
        if alone is not None:
            difference = "new in the cut" if alone == "cut" else "gone from the cut"
        elif left is None or right is None or left_member != right_member:
            difference = f"in {left_member} against {right_member}" + ("" if left is not None and right is not None else ", absent or not one member's")
        else:
            difference = first_difference(left, right)
        slots = stack_map(left, right) if difference is not None and left is not None and right is not None else None
        alike = alike and difference is None
        slots_only = slots_only and (difference is None or slots is not None)
        verdict = "identical" if difference is None else (f"identical but for native stack slots {slots}" if slots is not None else "DIFFERS, " + difference)
        lines.append(f"  routine {symbol[:80]} ({right_member or left_member}, from {via.get((symbol, near), '?')[:60]}): {verdict}")
        if difference is not None and slots is None:
            whole = left is not None and right is not None and left_member == right_member
            differing.append(("routine" if whole or alone is not None else "fixed", symbol, alone, len(lines) - 1))
        for member, instructions in ((left_member, left), (right_member, right)):
            for callee in _called(instructions or []):
                via.setdefault((callee, member), symbol)
                called.add((callee, member))
    lines.insert(0, "identical" if alike else ("identical but for native stack slots" if slots_only else "NOT IDENTICAL"))
    differing = [(kind, name, index, line + 1) for kind, name, index, line in differing]
    return lines, alike or slots_only, {symbol for symbol, _ in done}, differing


def regions(path, opcodes_path, library=None):
    """`_execute` as the kernel's code is judged in it: its instructions by address, each region's bounds (each row
    from its label to the next, and `PRE`, the code before the first label), the trap reporter's entry and whether a
    jump table is read. A branch out of a region is written by the region it reaches (AQ408)."""
    pages = handler_check._rows(opcodes_path)
    _, start = dispatch_check._code(path)
    names = subprocess.run(["xcrun", "llvm-nm", path], capture_output=True, text=True).stdout
    lines = disassembly(path, re.search(r"^[0-9a-f]+ t (\S*vmL8_executeE\S*)$", names, re.M).group(1))
    labels = []
    for page, symbol in (("primary", "_PRIMARY"), ("extended", "_EXTENDED")):
        data, base = handler_check._table_words(path, symbol)
        for index, name in enumerate(pages[page]):
            labels.append((struct.unpack_from("<Q", data, base + 8 * index)[0] + start, name))
    code = {address: (text, target, [describe(path, None, *pair, library) for pair in data]) for address, text, target, data in lines}
    return execute_from(code, labels, start, lambda value: _symbol_at(path, None, value),
                        any(name.startswith("lJTI") for _, _, _, data in lines for name, _ in data))


def _ends(text):
    """Whether an instruction ends a straight line: any branch but a call."""
    return bool(_BRANCH.match(text)) and not text.startswith("bl\t") or text.split()[0] in ("br", "ret")


def execute_from(code, labels, start, elsewhere, jump_tables=False):
    """The judged form of `_execute` from its instructions {address: (text, `b`/`bl` symbol, data described)}, its
    rows' labels [(address, row)] and its start: each instruction normalised against its region; the regions'
    bounds; and the trap reporter's entry, every address of the straight line that holds a call of
    `bytecode::trap_of`, from the instruction after the branch before it to the first branch after it (the trap's
    entries reach it there with the trap's kind made, or before the call with it to make)."""
    labels = sorted(labels)
    first, last = min(code), max(code) + 4
    starts = [address for address, _ in labels]

    def outside(value):
        if not first <= value < last:
            return elsewhere(value)
        index = bisect.bisect_right(starts, value) - 1
        return f"PRE+{value - first}" if index < 0 else f"OUT:{labels[index][1]}+{value - labels[index][0]}"
    bounds, normal = [], {}
    for index, (address, name) in enumerate([(first, "PRE")] + labels):
        end = labels[index][0] if index < len(labels) else last
        bounds.append((name, address, end))
        for at in range(address, end, 4):
            if at in code:
                text, target, data = code[at]
                normal[at] = _normal(text, address, end, target, outside, data)
    entries = set()
    for at, (text, target, _) in code.items():
        if target is not None and "8bytecode7trap_of" in target:
            low, high = at, at
            while low - 4 in code and not _ends(code[low - 4][0]):
                low -= 4
            while high + 4 in code and not _ends(code[high][0]):
                high += 4
            entries |= set(range(low, high + 4, 4))
    return {"code": code, "normal": normal, "bounds": bounds, "start": start, "entries": entries, "jump_tables": jump_tables}


def _walk(code, roots, stop):
    """The addresses of `_execute` reachable from the roots by falling through and by direct branches, a `br` being
    a dispatch to a row's label (the kernel's rows are the roots), never entering an address of `stop`; and the
    addresses of `stop` reached."""
    seen, hit, todo = set(), set(), list(roots)
    while todo:
        at = todo.pop()
        if at in stop:
            hit.add(at)
            continue
        if at in seen or at not in code:
            continue
        seen.add(at)
        text, target, _ = code[at]
        operation = text.split()[0]
        if operation not in ("b", "br", "ret"):
            todo.append(at + 4)
        if _BRANCH.match(text) and operation != "bl" and target is None:
            match = re.search(r"0x([0-9a-f]+)(\s*<[^>]*>)?$", text.split(";")[0].strip())
            if match:
                todo.append(int(match.group(1), 16))
    return seen, hit


def differing_places(left, right, frame):
    """Every instruction of a region that differs, by its index on each side (AQ411): the two run-side lists aligned
    (difflib's opcodes), each instruction in a stretch that is not equal on its side, but for a pair that differs
    only by a stack slot under `_execute`'s one frame map. A stretch empty on one side gives that side none."""
    base, cut, slot_pairs = [], [], []
    for tag, low, high, other_low, other_high in difflib.SequenceMatcher(None, left, right, autojunk=False).get_opcodes():
        if tag == "equal":
            continue
        if tag == "replace" and high - low == other_high - other_low:
            for index, other in zip(range(low, high), range(other_low, other_high)):
                if _SLOT.sub(r"\1S", left[index]) == _SLOT.sub(r"\1S", right[other]):
                    slot_pairs.append((index, other))
                else:
                    base.append(index)
                    cut.append(other)
            continue
        base += list(range(low, high))
        cut += list(range(other_low, other_high))
    # The pairs that differ by a stack slot alone are judged together (AQ414): one working copy of the frame's map
    # through all of them in order; if every one agrees they are skipped, and if any disagrees every one is counted.
    working = dict(frame)
    if not all(stack_map([left[index]], [right[other]], working) is not None for index, other in slot_pairs):
        base += [index for index, _ in slot_pairs]
        cut += [other for _, other in slot_pairs]
    return sorted(base), sorted(cut)


def _addresses(execute, addresses):
    """Each region's run-side addresses, in the order and number `_view` gives its instructions."""
    found = {}
    for name, low, high in execute["bounds"]:
        kept = [at for at in range(low, high, 4) if at in addresses and at in execute["normal"]]
        while kept and execute["normal"][kept[-1]] == "nop":
            kept.pop()
        found[name] = kept
    return found


def _view(execute, addresses):
    """Each region's instructions at the addresses given, {region: (instructions, start in `_execute`)}."""
    found = {}
    for name, low, high in execute["bounds"]:
        instructions = [execute["normal"][at] for at in range(low, high, 4) if at in addresses and at in execute["normal"]]
        while instructions and instructions[-1] == "nop":
            instructions.pop()
        found[name] = (instructions, low - execute["start"])
    return found


_RUNNER_SYMBOLS = {}
_LAUNCHES = {}
_EXECUTE = re.compile(r"^__ZN11pyco_script2vmL8_executeE")
_RELEASE = re.compile(r"^__ZN11pyco_script2vmL16_release_countedE")


def runner_symbols(runner):
    """A linked runner's code symbols, {name: [address]}, from its own table."""
    if runner not in _RUNNER_SYMBOLS:
        found = {}
        for line in subprocess.run(["nm", runner], capture_output=True, text=True).stdout.split("\n"):
            fields = line.split()
            if len(fields) == 3 and fields[1] in "tT":
                found.setdefault(fields[2], []).append(int(fields[0], 16))
        _RUNNER_SYMBOLS[runner] = found
    return _RUNNER_SYMBOLS[runner]


def _locate(runner, pattern=None, symbol=None):
    """The one address of a symbol in a runner's table, and a problem line when it has none or more than one."""
    names = runner_symbols(runner)
    found = [(name, address) for name, addresses in names.items() for address in addresses
             if (symbol is not None and name == symbol) or (pattern is not None and pattern.match(name) and ".cold" not in name)]
    if len(found) != 1:
        return None, f"{symbol or pattern.pattern} has {len(found)} addresses in {runner}, not one"
    return found[0][1], None


def _launch(lldb, runner, arguments, commands):
    """lldb's output for one launch of the runner, its commands given; read once (the self-test plants it). The
    runner is launched from a copy of its own in a fresh directory, so a launch past its 900 s limit ends lldb's
    group and then every process of that copy's path, a path no other run shares; the output says what it ended."""
    key = (runner, tuple(arguments), tuple(commands))
    if key not in _LAUNCHES:
        directory = tempfile.mkdtemp(prefix="kernel_code_", dir=os.path.dirname(os.path.abspath(runner)))
        copy = os.path.join(directory, os.path.basename(runner))
        shutil.copy2(runner, copy)
        command = [lldb, "--batch"] + [item for line in commands for item in ("-o", line)]
        command += ["-o", "run", "-o", "breakpoint list", "-k", "bt 6", "-k", "process kill", "-k", "quit", "--", copy] + list(arguments)
        process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", start_new_session=True)
        try:
            output, _ = process.communicate(timeout=900)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.communicate()
            ended = subprocess.run(["pgrep", "-f", copy], capture_output=True, text=True).stdout.split()
            for pid in ended:
                subprocess.run(["kill", "-9", pid])
            output = f"the launch passed its 900 s limit; ended lldb's group and {len(ended)} process(es) of {copy}"
        shutil.rmtree(directory, ignore_errors=True)
        _LAUNCHES[key] = output
    return _LAUNCHES[key]


def hit_counts(lldb, runner, case, targets, controls):
    """Whether one launch of the runner's case (`--benchmark`, the judged phase and every other the case runs)
    executes each target, (label, address); and the controls, (name, address), which it must. Each breakpoint
    continues and disables itself at its first hit, a target's printing a mark and where, so a count is 0 or at least
    one and an instruction run millions of times costs one trap. A breakpoint's count is read from its own line, or
    from its one location's (a breakpoint disabled at its hit lists it there), each at its one address. It gives
    {label: hits}, {control: hits}, where each target was hit, and problems."""
    breakpoints = [(label, address, True) for label, address in targets] + [(name, address, False) for name, address in controls]
    commands = []
    for number, (label, address, shown) in enumerate(breakpoints, 1):
        commands.append(f'breakpoint set -a {address:#x} -s {os.path.basename(runner)} -G true'
                        + (f' -C "script print(\\"kernel_code hit {number}\\")" -C "bt 8"' if shown else "") + f' -C "breakpoint disable {number}"')
    text = _launch(lldb, runner, [case, "--benchmark"], commands)
    problems = [] if re.search(r"exited with status = 0 ", text) else [f"the launch of {case} in {runner} did not end with status 0: {text[-200:]!r}"]
    run_text, _, listed = text.rpartition("(lldb) breakpoint list")
    hits, wheres = {}, {}
    for number, (label, address, shown) in enumerate(breakpoints, 1):
        own = re.search(rf"^{number}: address = \S+\[0x0*{address:x}\], locations = (\d+)(.*)$", listed, re.M)
        place = re.search(rf"^\s+{number}\.1: where = .*?address = (?:\S+\[)?0x0*{address:x}\]?, (?:un)?resolved, hit count = (\d+)", listed, re.M)
        count = re.search(r"hit count = (\d+)", own.group(2)) if own else None
        if own is None or own.group(1) != "1" or place is None:
            problems.append(f"the breakpoint on {label} at {address:#x} is not one location at that address in {runner}")
            continue
        hits[label] = int(count.group(1)) if count else int(place.group(1))
        if shown and hits[label]:
            after = run_text.split(f"kernel_code hit {number}\n", 1)
            frames = re.findall(r"frame #\d+: 0x[0-9a-f]+ \S+`(\S+)", after[1].split("kernel_code hit ")[0]) if len(after) > 1 else []
            wheres[label] = " < ".join(name[:50] for name in frames[:4]) or "(no frames printed)"
    return {label: hits.get(label) for label, _ in targets}, {name: hits.get(name) for name, _ in controls}, wheres, problems


def executed(lldb, runners, kernel, counted, items, sides):
    """The hit count (the auditor's ruling of 2026-11-22 on AQ408's finding): each item that differs on the run's
    side counted in one launch of the kernel's case in each side's runner, a routine at its symbol's one address, a
    region at every instruction that differs (`_execute`'s address plus each offset in that side's object, AQ411), a
    side's places in `sides`, none for a routine that stands on the other side alone (AQ645), with `_execute` and, for a kernel with counted slots, `_release_counted` as controls. It gives a line per item,
    whether none was executed, and the refusals."""
    lines, refusals, any_hit, controls_seen = [], [], False, {}
    per_item = {item: [] for item in items}
    for side, runner in zip(("base", "cut"), runners):
        targets, owners = [], {}
        for item in items:
            kind, name = item
            if kind == "routine":
                stands = bool(sides[side].get(item))
                address, problem = _locate(runner, symbol=name) if stands else (None, None)
                places = [(f"{name}@{side}", address)] if stands and problem is None else []
            else:
                start, problem = _locate(runner, pattern=_EXECUTE)
                places = [(f"{name}+{offset:#x}@{side}", start + offset) for offset in sides[side].get(item, [])] if problem is None else []
            if problem:
                refusals.append(f"  REFUSED: {problem}")
            for label, address in places:
                targets.append((label, address))
                owners[label] = item
        controls = []
        for label, pattern in (("_execute", _EXECUTE),) + ((("_release_counted", _RELEASE),) if counted else ()):
            address, problem = _locate(runner, pattern=pattern)
            if problem:
                refusals.append(f"  REFUSED: control {problem}")
            else:
                controls.append((label, address))
        if refusals:
            continue
        hits, control_hits, wheres, problems = hit_counts(lldb, runner, f"{kernel}_is_benchmarked", targets, controls)
        refusals += [f"  REFUSED: {problem}" for problem in problems]
        for label, count in control_hits.items():
            controls_seen[f"{label}@{side}"] = count
            if count is not None and count < 1:
                refusals.append(f"  REFUSED: the control {label} has no hit in the {side}'s runner")
        for label, item in owners.items():
            if hits.get(label) is not None:
                per_item[item].append((label, hits[label], wheres.get(label)))
                any_hit = any_hit or hits[label] > 0
    control_text = ", ".join(f"{label} {'at least one hit' if count else 'no hit'}" for label, count in sorted(controls_seen.items()))
    for item, counts in per_item.items():
        if any(count for _, count, _ in counts):
            where = "; ".join(f"{label}: {where}" for label, count, where in counts if count)
            lines.append(f"EXECUTED by the kernel's run ({where}) [whole process, O0 and the guards included: tell the auditor]")
        else:
            where = [side for side in ("base", "cut") if any(label.endswith("@" + side) for label, _, _ in counts)]
            where = f"the {where[0]}'s runner" if len(where) == 1 and item[0] == "routine" else "each runner"
            lines.append(f"not executed by the kernel's run (0 hits in {where} at {len(counts)} place(s); control {control_text}; a breakpoint stops counting at its first hit)")
    return lines, not any_hit and not refusals, refusals


def compare_execute(rows, base, cut, base_library, cut_library, runners=None, kernel=None, counted=False, lldb=None):
    """The kernel's verdict on its run's side, and its trap path listed apart (the auditor's ruling on AQ408's
    finding, 2026-11-22): every region and routine reachable from the kernel's rows without entering the trap
    reporter decides, as `compare` judges it; what is reachable only through the reporter, which a passing run never
    executes, is listed under `trap path`, each with its verdict, and does not decide. Refused, NOT IDENTICAL, when
    either object has no trap entry or reads a jump table, or when `bytecode::trap_of` is called anywhere on the
    run's side. Given both runners, what differs on the run's side, but for a row that is new or gone and a routine in
    another member, is counted by `executed`: if neither runner's launch of the kernel executes it, it is listed and
    does not decide. A routine one library lacks is counted in the other's runner alone (AQ645)."""
    refusals = []
    for side, execute in (("base", base), ("cut", cut)):
        if not execute["entries"]:
            refusals.append(f"  REFUSED: the {side}'s _execute has no trap entry (a straight line calling bytecode::trap_of)")
        if execute["jump_tables"]:
            refusals.append(f"  REFUSED: the {side}'s _execute reads a jump table, whose targets this walk does not follow")
    if refusals:
        return ["NOT IDENTICAL"] + refusals, False, set()
    run, trap = {}, {}
    for side, execute in (("base", base), ("cut", cut)):
        labels = {name: low for name, low, _ in execute["bounds"]}
        reached, hit = _walk(execute["code"], [labels[row] for row in rows if row in labels], execute["entries"])
        trap_reached, _ = _walk(execute["code"], sorted(hit), set())
        run[side], trap[side] = reached, trap_reached - reached
    run_rows = {name for side, execute in (("base", base), ("cut", cut)) for name, low, high in execute["bounds"]
                if any(at in run[side] for at in range(low, high, 4))}
    lines, decided, judged, differing = compare(rows | run_rows, _view(base, run["base"]), _view(cut, run["cut"]),
                                                base_library, cut_library, named=rows)
    if not decided and runners and all(kind in ("routine", "region") for kind, _, _, _ in differing):
        sides, place_refusals = {"base": {}, "cut": {}}, []
        for kind, name, payload, _ in differing:
            if kind != "region":
                # A routine's one place is its start, on each side it stands on.
                for side in ("base", "cut"):
                    sides[side][(kind, name)] = [0] if payload in (None, side) else []
                continue
            indices = dict(zip(("base", "cut"), differing_places(*payload)))
            if not indices["base"] and not indices["cut"]:
                place_refusals.append(f"  REFUSED: {name} differs and gives no instruction to count on either side (AQ414)")
            for side, execute in (("base", base), ("cut", cut)):
                places = _addresses(execute, run[side]).get(name, [])
                if any(index >= len(places) for index in indices[side]):
                    place_refusals.append(f"  REFUSED: {name}'s differing instruction lies past its {side}'s run-side places")
                sides[side][(kind, name)] = [places[index] - execute["start"] for index in indices[side] if index < len(places)]
        items = [(kind, name) for kind, name, _, _ in differing]
        verdicts, none_run, counted_refusals = executed(lldb, runners, kernel, counted, items, sides)
        counted_refusals = place_refusals + counted_refusals
        none_run = none_run and not place_refusals
        for (kind, name, index, line), verdict in zip(differing, verdicts):
            lines[line] = lines[line].replace("DIFFERS, ", f"DIFFERS, {verdict}; ", 1)
        if counted_refusals:
            lines += counted_refusals
        elif none_run:
            decided = True
            lines[0] = "identical but for native stack slots" if any("identical but for native stack slots {" in line for line in lines) else "identical"
    places = " ".join(f"{side} +{min(execute['entries']) - execute['start']:#x} to +{max(execute['entries']) - execute['start']:#x}"
                      for side, execute in (("base", base), ("cut", cut)))
    lines.insert(1, f"  trap entry: {places}; entered from the run's side: {'yes' if trap['base'] or trap['cut'] else 'no'}")
    if not runners:
        lines.insert(2, "  no runners given: what differs on the run's side decides, uncounted")
    called_trap = sorted(symbol for symbol in judged if "8bytecode7trap_of" in symbol)
    if called_trap:
        lines[0], decided = "NOT IDENTICAL", False
        lines.insert(2, "  REFUSED: bytecode::trap_of is called on the run's side, outside the trap entry")
    trap_rows = {name for side, execute in (("base", base), ("cut", cut)) for name, low, high in execute["bounds"]
                 if any(at in trap[side] for at in range(low, high, 4))}
    if trap_rows:
        trap_lines, _, _, _ = compare(trap_rows, _view(base, trap["base"]), _view(cut, trap["cut"]), base_library,
                                   cut_library, named=trap_rows, exclude=judged)
        lines.append(f"  trap path (does not decide): {trap_lines[0]}")
        lines += ["  trap path:" + line[1:] for line in trap_lines[1:]]
    return lines, decided, judged


def self_test():
    """first_difference and compare's verdict on planted regions: alike, one instruction changed, one longer, a row
    gone; and _normal writing addresses alike."""
    same = ["ldr\tx8, [x8]", "br\tx8"]
    held = first_difference(same, list(same)) is None
    held = held and first_difference(same, ["ldr\tx9, [x8]", "br\tx8"]) is not None
    held = held and first_difference(same, same + ["nop"]) is not None
    held = held and _normal("b.eq\t0x10005a57c ; x", 0x10005a500, 0x10005a600) == "b.eq\tR+124"
    held = held and _normal("b.eq\t0x10005a57c", 0x10005a600, 0x10005a700) == "b.eq\tOUT"
    # AQ405: an immediate off a register that is not sp DIFFERS; a stack slot renumbered alone reads as slots.
    held = held and stack_map(["ldr\tx8, [x21, #0x78]"], ["ldr\tx8, [x21, #0x80]"]) is None
    held = held and first_difference(["ldr\tx8, [x21, #0x78]"], ["ldr\tx8, [x21, #0x80]"]) is not None
    held = held and stack_map(["ldr\tx8, [sp, #0x50]", "str\tx24, [sp, #0x70]"], ["ldr\tx8, [sp, #0x48]", "str\tx24, [sp, #0x68]"]) == {"0x50": "0x48", "0x70": "0x68"}
    held = held and stack_map(["ldr\tx8, [sp, #0x50]", "str\tx8, [sp, #0x50]"], ["ldr\tx8, [sp, #0x48]", "str\tx8, [sp, #0x40]"]) is None
    held = held and stack_map(["stur\twzr, [x29, #-0x80]", "str\tx8, [sp, #0x80]"], ["stur\twzr, [x29, #-0x98]", "str\tx8, [sp, #0x80]"]) == {"x29:-0x80": "x29:-0x98"}
    held = held and stack_map(["stur\twzr, [x29, #-0x80]"], ["stur\twzr, [x28, #-0x98]"]) is None
    held = held and _normal("adrp\tx8, 0x0 <__Zown_map+0x40>") == _normal("adrp\tx8, 0x0 <__Znew_map+0x8>") == "adrp\tx8, A"
    held = held and _listing_alone("==== a\nProcess 7 launched: '/x/y' (arm64)\nfunction 1 f () -> ()\n") == "==== a\nfunction 1 f () -> ()\n"
    base = {"call": (same, 48), "step": (same, 8)}
    held = held and compare({"call", "step"}, base, dict(base), "", "")[1]
    held = held and not compare({"call"}, base, {"call": (same + ["nop"], 4)}, "", "")[1]
    held = held and not compare({"step"}, base, {"call": (same, 48)}, "", "")[1]
    # AQ404: a kernel, not its file: calls_1 (a loop calling slots_1) identical where calls_through (a value made of
    # slots_1, called through by `through`'s loop) is not, the base having no call_function.
    listing = ("==== counted\nfunction 8 slots_1 (int32) -> (int32)\n     0  load_immediate r0, int32 0\n     2  return_values r0, 1\n"
               "function 9 through (int32, address) -> (int32)\n     0  step\n     1  call_function r6 signature 0, r5, 1 in, 1 out\n"
               "     3  branch_less_signed r2, r0 -> 0\n     5  return_values r0, 1\n"
               "function 10 calls_through (int32) -> (int32)\n     0  function_make r1, function 8 slots_1\n"
               "     2  call 9 through, r0, 2 in, 1 out\n     4  return_values r0, 1\n"
               "function 11 calls_1 (int32) -> (int32)\n     0  step\n     1  call 8 slots_1, r4, 1 in, 1 out\n"
               "     3  branch_less_signed r1, r0 -> 0\n     5  return_values r0, 1\n")
    listed = functions(listing)
    one, through = kernel_rows(listed, "calls_1"), kernel_rows(listed, "calls_through")
    regions_base = {row: (same, 8) for row in ("step", "call", "branch_less_signed", "return_values", "load_immediate", "function_make")}
    regions_cut = dict(regions_base, call_function=(same, 16))
    held = held and one == {"step", "call", "branch_less_signed", "return_values", "load_immediate"}
    held = held and "call_function" in through and "load_immediate" in through
    held = held and compare(one, regions_base, regions_cut, "", "")[1] and not compare(through, regions_base, regions_cut, "", "")[1]
    # AQ406: the bytecode, by the base's and the cut's listings. Renumbered functions, records and constants alone
    # are the same code; a row gained in a reached function, or a function no longer reached, is not.
    renumbered = (listing.replace("function 8 slots_1", "function 12 slots_1").replace("call 8 slots_1", "call 12 slots_1")
                  .replace("load_immediate r0, int32 0", "load_constant r0, int32 constant 3 (5), record 2"))
    base_text = listing.replace("load_immediate r0, int32 0", "load_constant r0, int32 constant 0 (5), record 0")
    gained = base_text.replace("     2  return_values r0, 1\nfunction 9", "     1  move r1, r0\n     2  return_values r0, 1\nfunction 9")
    unreached = base_text.replace("     1  call 8 slots_1, r4, 1 in, 1 out", "     1  move r4, r4")
    regions_load = dict(regions_base, load_constant=(same, 8), move=(same, 8))
    held = held and judge("calls_1", base_text, renumbered, regions_load, dict(regions_load), "", "")[1]
    held = held and not judge("calls_1", base_text, gained, regions_load, dict(regions_load), "", "")[1]
    held = held and "function slots_1, line 2" in (bytecode_difference(base_text, gained, "calls_1") or "")
    held = held and "against calls_1" in (bytecode_difference(base_text, unreached, "calls_1") or "")
    # A routine by its relocation, and the routines it calls in turn across the library's members (AQ407): `__Za` in
    # vm.cpp.o calls `__Zb` in other.cpp.o, which calls `__Zl`, a local name both members define (other.cpp.o's is
    # the one it reaches); a difference in another member two calls deep is found, the padding is not one, and a
    # symbol the library does not define is the system's.
    held = held and _normal("bl\t0x640 <__Zexecute+0x40>", 0x600, 0x700, "__Za") == "bl\t__Za"
    held = held and _normal("bl\t0x640 <__Zexecute+0x40>", 0x600, 0x700) == "bl\tR+64"
    calls_b, calls_l = [(0, "bl\t0x0 <__Za>", "__Zb", []), (4, "ret", None, [])], [(8, "bl\t0x8 <__Zb>", "__Zl", []), (12, "ret", None, [])]
    for library, other_b, vm_l in (("base.a", [], [(0, "ret", None, [])]), ("cut.a", [(16, "nop", None, [])], [(0, "nop", None, [])]),
                                   ("pad.a", [(16, "nop", None, [])], [(0, "ret", None, [])]), ("same.a", [], [(0, "nop", None, [])])):
        _LIBRARIES[library] = {"__Za": [VM_MEMBER], "__Zb": ["other.cpp.o"], "__Zl": [VM_MEMBER, "other.cpp.o"]}
        _OBJECTS.update({(library, "__Za", VM_MEMBER): calls_b, (library, "__Zl", VM_MEMBER): vm_l,
                         (library, "__Zl", "other.cpp.o"): [(0, "ret", None, [])]})
        _OBJECTS[(library, "__Zb", "other.cpp.o")] = (calls_l + [(16, "ret", None, [])] if library == "base.a" or library == "same.a" else
                                                      calls_l + other_b + [(20, "ret", None, [])] if library == "cut.a" else
                                                      calls_l + [(16, "ret", None, [])] + other_b)
    calling = {"call": (["bl\t__Za", "bl\t__Zfree"], 0)}
    held = held and compare({"call"}, calling, dict(calling), "base.a", "pad.a")[1]
    held = held and not compare({"call"}, calling, dict(calling), "base.a", "cut.a")[1]
    held = held and compare({"call"}, calling, dict(calling), "base.a", "same.a")[1]
    held = held and "  routine __Zfree: the system's, the library defines none" in compare({"call"}, calling, dict(calling), "base.a", "base.a")[0]
    # AQ408: a branch out of a region by the region it reaches; that region compared too, to a closure; one frame map
    # for `_execute`'s rows. A tail call `b` by its relocation's symbol, its routine compared.
    held = held and _normal("b\t0x700 <x>", 0x600, 0x680, None, lambda value: f"OUT:step+{value - 0x6c0}") == "b\tOUT:step+64"
    held = held and _normal("b\t0x700 <x>", 0x600, 0x680, "__Ztail") == "b\t__Ztail" and _called(["b\t__Ztail"]) == {"__Ztail"}
    held = held and _normal("tbnz\tw8, #0x13, 0x610 <x>", 0x600, 0x680) == "tbnz\tw8, #0x13, R+16"
    _FILES[("labels.o", None)] = (b"", [("__TEXT", "__text", 0, 64, 0, False)], [(0, "__Zf", 1), (0, "ltmp0", 1), (32, "__Zg", 1)])
    held = held and _symbol_at("labels.o", None, 8) == "SYM:__Zf+8" and _symbol_at("labels.o", None, 40) == "SYM:__Zg+8"
    out = {"call": (["b\tOUT:slow+0"], 0), "slow": (["ret"], 8), "fast": (["ret"], 16)}
    held = held and not compare({"call"}, out, dict(out, call=(["b\tOUT:fast+0"], 0)), "", "")[1]
    held = held and not compare({"call"}, out, dict(out, slow=(["nop", "ret"], 8)), "", "")[1]
    held = held and "  slow (reached): identical; starts mod 64: base 8, cut 8" in compare({"call"}, out, dict(out), "", "")[0]
    frames = {"call": (["ldr\tx8, [sp, #0x50]"], 0), "step": (["str\tx9, [sp, #0x50]"], 8)}
    held = held and compare({"call", "step"}, frames, {"call": (["ldr\tx8, [sp, #0x48]"], 0), "step": (["str\tx9, [sp, #0x48]"], 8)}, "", "")[1]
    held = held and not compare({"call", "step"}, frames, {"call": (["ldr\tx8, [sp, #0x48]"], 0), "step": (["str\tx9, [sp, #0x40]"], 8)}, "", "")[1]
    # AQ409: data by its relocation: a named symbol by its name, the dispatch tables by name, a constant pool's label
    # by its bytes, so a label renumbered over the same bytes is alike and a changed constant is not.
    pool = b"ABCDEFGH" + b"ABCDEFGX"
    _FILES[("pool.o", None)] = (pool, [("__TEXT", "__literal8", 0x100, 16, 0, False)], [(0x100, "lCPI1_0", 1), (0x108, "lCPI7_0", 1)])
    _FILES[("pool2.o", None)] = (pool, [("__TEXT", "__literal8", 0x100, 16, 0, False)], [(0x100, "lCPI3_0", 1), (0x108, "lCPI9_0", 1)])
    held = held and describe("pool.o", None, "lCPI1_0", 0) == describe("pool2.o", None, "lCPI3_0", 0)
    held = held and describe("pool.o", None, "lCPI1_0", 0) != describe("pool2.o", None, "lCPI9_0", 0)
    held = held and describe("pool.o", None, "__ZN11pyco_script2vmL6_CODESE", 8) == "__ZN11pyco_script2vmL6_CODESE+8 (the system's)"
    # AQ412: a named table by its bytes, a pointer table by its relocations' targets, a section-relative relocation
    # refused, and a table another member defines read there.
    table = [("__TEXT", "__const", 0x100, 8, 0, False)]
    _FILES[("named.o", None)] = (b"ABCDEFGH", table, [(0x100, "__ZTable", 1)])
    _FILES[("named2.o", None)] = (b"ABCDEFGX", table, [(0x100, "__ZTable", 1)])
    _FILES[("named3.o", None)] = (b"ABCDEFGH", table, [(0x100, "__ZTable", 1)])
    held = held and describe("named.o", None, "__ZTable", 0) != describe("named2.o", None, "__ZTable", 0)
    held = held and describe("named.o", None, "__ZTable", 0) == describe("named3.o", None, "__ZTable", 0)
    for path, target in (("pointers.o", "__Za"), ("pointers2.o", "__Zb")):
        _FILES[(path, None)] = (b"\0" * 8, table, [(0x100, "__ZPointers", 1)])
        _RELOCATIONS[(path, None)] = {1: [(0x100, 0, 1, target)]}
    held = held and describe("pointers.o", None, "__ZPointers", 0) != describe("pointers2.o", None, "__ZPointers", 0)
    _FILES[("local.o", None)] = (b"\0" * 8, table, [(0x100, "__ZPointers", 1)])
    _RELOCATIONS[("local.o", None)] = {1: [(0x100, 0, 0, 2)]}
    held = held and describe("local.o", None, "__ZPointers", 0).startswith("REFUSED")
    for library, blob in (("data.a", b"ABCDEFGH"), ("data2.a", b"ABCDEFGX")):
        _DATA[library] = {"__ZTable": ["other.cpp.o"]}
        _FILES[(library, VM_MEMBER)] = (b"", [], [])
        _FILES[(library, "other.cpp.o")] = (blob, table, [(0x100, "__ZTable", 1)])
    held = held and describe("data.a", VM_MEMBER, "__ZTable", 0, "data.a") != describe("data2.a", VM_MEMBER, "__ZTable", 0, "data2.a")
    # AQ415: code taken by its address joins the routines compared; a string two pointers deep is read by its bytes.
    for library, body in (("addr_base.a", "ret"), ("addr_cut.a", "nop")):
        _LIBRARIES[library] = {"__Zaddr": [VM_MEMBER]}
        _OBJECTS[(library, "__Zaddr", VM_MEMBER)] = [(0, body, None, []), (4, "ret", None, [])]
    by_address = {"call": (["adrp\tx8, A @CODE:__Zaddr"], 0)}
    held = held and not compare({"call"}, by_address, dict(by_address), "addr_base.a", "addr_cut.a")[1]
    held = held and compare({"call"}, by_address, dict(by_address), "addr_base.a", "addr_base.a")[1]
    for path, text in (("deep.o", b"hello\0\0\0"), ("deep2.o", b"hellp\0\0\0")):
        _FILES[(path, None)] = (b"\0" * 16 + text, [("__DATA", "__const", 0x100, 16, 0, False), ("__TEXT", "__cstring", 0x200, 8, 16, False)],
                                [(0x100, "__ZTop", 1), (0x108, "l_mid", 1), (0x200, "l_.str.1", 2)])
        _RELOCATIONS[(path, None)] = {1: [(0x100, 0, 1, "l_mid"), (0x108, 0, 1, "l_.str.1")]}
    held = held and describe("deep.o", None, "__ZTop", 0) != describe("deep2.o", None, "__ZTop", 0)
    _FILES[("cycle.o", None)] = (b"\0" * 8, table, [(0x100, "__ZSelf", 1)])
    _RELOCATIONS[("cycle.o", None)] = {1: [(0x100, 0, 1, "__ZSelf")]}
    held = held and "CYCLE:__ZSelf" in describe("cycle.o", None, "__ZSelf", 0)
    refused = {"call": (["adrp\tx8, A @REFUSED: __ZT is defined in 2 members"], 0)}
    held = held and not compare({"call"}, refused, dict(refused), "", "")[1]
    held = held and _normal("ldr\td0, [x8]", data=[describe("pool.o", None, "lCPI1_0", 0)]) != _normal("ldr\td0, [x8]", data=[describe("pool2.o", None, "lCPI9_0", 0)])
    held = held and _normal("adrp\tx8, 0x0 <ltmp0>", data=["__ZA"]) != _normal("adrp\tx8, 0x0 <ltmp0>", data=["__ZB"])
    # The trap path (the ruling on AQ408's finding): a planted `_execute` whose row branches into the trap reporter's
    # line and to the epilogue. A trap tail that differs holds the verdict and is shown; an epilogue (reached around
    # the reporter) that differs does not; a routine reached both through the reporter and around it that differs
    # does not; an object with no trap entry is refused.
    trap_of = "__ZN11pyco_script8bytecode7trap_ofENS_4core13scalar_trap_tE"

    def planted(tail="mov\tw1, #0x0", end="ret", both="ret", trap=True, after="ret"):
        code = {0x100: ("cbz\tx0, 0x204 <x>", None, []), 0x104: ("bl\t0x104 <x>", "__Zboth", []),
                0x108: ("b.eq\t0x300 <x>", None, []), 0x10c: ("br\tx8", None, []),
                0x1fc: ("br\tx8", None, []), 0x200: ("mov\tw0, #0x1", None, []),
                0x204: ("bl\t0x204 <x>", trap_of if trap else "__Zother", []), 0x208: (tail, None, []),
                0x20c: ("bl\t0x20c <x>", "__Zboth", []), 0x210: ("bl\t0x210 <x>", "__Ztrapfn", []),
                0x214: ("b\t0x300 <x>", None, []), 0x300: (end, None, []), 0x304: (after, None, [])}
        return code, both

    for library, both in (("trap_base.a", "ret"), ("trap_both.a", "nop")):
        _LIBRARIES[library] = {"__Zboth": [VM_MEMBER], "__Ztrapfn": [VM_MEMBER]}
        _OBJECTS[(library, "__Zboth", VM_MEMBER)] = [(0, both, None, []), (4, "ret", None, [])]
        _OBJECTS[(library, "__Ztrapfn", VM_MEMBER)] = [(0, "ret" if library == "trap_base.a" else "nop", None, []), (4, "ret", None, [])]
    labels = [(0x100, "row"), (0x1fc, "other"), (0x300, "end")]

    def built(**changes):
        code, _ = planted(**changes)
        return execute_from(code, labels, 0x100, lambda value: f"SYM:?+{value}")
    trap_base = built()
    lines, decided, _ = compare_execute({"row"}, trap_base, built(tail="mov\tw1, #0x9"), "trap_base.a", "trap_base.a")
    held = held and decided and any("trap path: other: DIFFERS" in line for line in lines)
    held = held and trap_base["entries"] == set(range(0x200, 0x218, 4))
    held = held and not compare_execute({"row"}, trap_base, built(end="nop"), "trap_base.a", "trap_base.a")[1]
    lines, decided, _ = compare_execute({"row"}, trap_base, built(), "trap_base.a", "trap_both.a")
    held = held and not decided and any("__Zboth" in line and "DIFFERS" in line for line in lines if "trap path" not in line)
    held = held and any("__Ztrapfn" in line and "DIFFERS" in line for line in lines if "trap path" in line)
    held = held and compare_execute({"row"}, trap_base, built(trap=False), "trap_base.a", "trap_base.a")[0][:2] == [
        "NOT IDENTICAL", "  REFUSED: the cut's _execute has no trap entry (a straight line calling bytecode::trap_of)"]
    # The hit count (the ruling on AQ408's finding): planted runners and launches. A differing routine on the run's
    # side that no launch executes is listed and does not decide; one a launch executes decides; a routine the
    # runner's table lacks is refused; a control with no hit is refused; a differing region is counted at
    # `_execute`'s address plus its offset.
    global _launch, differing_places
    real_launch, planted_hits = _launch, {}

    def fake_launch(lldb, runner, arguments, commands):
        listing = []
        for number, command in enumerate(commands, 1):
            address = int(re.search(r"-a (0x[0-9a-f]+)", command).group(1), 16)
            count = planted_hits.get((runner, address), 0)
            # lldb's own form after the run: a breakpoint disabled at its hit keeps its count on its location's line.
            listing.append(f"{number}: address = run[{address:#018x}], locations = 1 Options: {'disabled' if count else 'enabled'} auto-continue")
            listing.append(f"  {number}.1: where = run`x, address = {address:#018x}, unresolved, hit count = {count} ")
        return "Process 1 exited with status = 0 (0x00000000)\n(lldb) breakpoint list\n" + "\n".join(listing) + "\n"
    _launch = fake_launch
    try:
        for runner in ("base.run", "cut.run"):
            _RUNNER_SYMBOLS[runner] = {"__Zboth": [0x1000], "__ZN11pyco_script2vmL8_executeEx": [0x2000]}
        _RUNNER_SYMBOLS["bare.run"] = {"__ZN11pyco_script2vmL8_executeEx": [0x2000]}
        both_runners = ("base.run", "cut.run")
        planted_hits = {(runner, 0x2000): 1 for runner in both_runners}
        lines, decided, _ = compare_execute({"row"}, trap_base, built(), "trap_base.a", "trap_both.a", both_runners, "k", False, "lldb")
        held = held and decided and any("__Zboth" in line and "not executed by the kernel's run (0 hits in each runner at 2 place(s); control _execute@base at least one hit" in line for line in lines)
        planted_hits[("cut.run", 0x1000)] = 1
        held = held and not compare_execute({"row"}, trap_base, built(), "trap_base.a", "trap_both.a", both_runners, "k", False, "lldb")[1]
        planted_hits = {(runner, 0x2000): 1 for runner in both_runners}
        lines, decided, _ = compare_execute({"row"}, trap_base, built(), "trap_base.a", "trap_both.a", ("base.run", "bare.run"), "k", False, "lldb")
        held = held and not decided and any("REFUSED: __Zboth has 0 addresses in bare.run" in line for line in lines)
        # AQ645: a routine the cut's library lacks, and one the base's does, each counted in the runner that has it,
        # beside a routine that differs on both sides; executed there, it decides, and absent from that runner's own
        # table it is refused.
        _LIBRARIES["trap_alone.a"] = {**_LIBRARIES["trap_both.a"], "__Zalone": [VM_MEMBER]}
        _OBJECTS[("trap_alone.a", "__Zboth", VM_MEMBER)] = [(0, "bl\t0x0 <x>", "__Zalone", []), (4, "ret", None, [])]
        _OBJECTS[("trap_alone.a", "__Zalone", VM_MEMBER)] = [(0, "ret", None, [])]
        _OBJECTS[("trap_alone.a", "__Ztrapfn", VM_MEMBER)] = _OBJECTS[("trap_base.a", "__Ztrapfn", VM_MEMBER)]
        _RUNNER_SYMBOLS["alone.run"] = {**_RUNNER_SYMBOLS["base.run"], "__Zalone": [0x1800]}
        for libraries, runners, side in ((("trap_base.a", "trap_alone.a"), ("base.run", "alone.run"), "cut"), (("trap_alone.a", "trap_base.a"), ("alone.run", "base.run"), "base")):
            planted_hits = {(runner, 0x2000): 1 for runner in runners}
            lines, decided, _ = compare_execute({"row"}, trap_base, built(), *libraries, runners, "k", False, "lldb")
            held = held and decided and any("__Zalone" in line and f"not executed by the kernel's run (0 hits in the {side}'s runner at 1 place(s)" in line for line in lines)
            held = held and any("__Zboth" in line and "0 hits in each runner at 2 place(s)" in line for line in lines)
            planted_hits[("alone.run", 0x1800)] = 1
            held = held and not compare_execute({"row"}, trap_base, built(), *libraries, runners, "k", False, "lldb")[1]
            lines, decided, _ = compare_execute({"row"}, trap_base, built(), *libraries, both_runners, "k", False, "lldb")
            held = held and not decided and any("REFUSED: __Zalone has 0 addresses in" in line for line in lines)
        planted_hits = {}
        lines, decided, _ = compare_execute({"row"}, trap_base, built(), "trap_base.a", "trap_both.a", both_runners, "k", False, "lldb")
        held = held and not decided and any("REFUSED: the control _execute has no hit" in line for line in lines)
        planted_hits = {(runner, 0x2000): 1 for runner in both_runners}
        lines, decided, _ = compare_execute({"row"}, trap_base, built(end="mov\tw2, #0x2"), "trap_base.a", "trap_base.a", both_runners, "k", False, "lldb")
        held = held and decided and any(line.startswith("  end (reached): DIFFERS, not executed") for line in lines)
        planted_hits[("cut.run", 0x2200)] = 1
        held = held and not compare_execute({"row"}, trap_base, built(end="mov\tw2, #0x2"), "trap_base.a", "trap_base.a", both_runners, "k", False, "lldb")[1]
        # AQ411: a region whose first differing instruction the run does not execute and a later one it does decides.
        planted_hits = {(runner, 0x2000): 1 for runner in both_runners}
        planted_hits[("cut.run", 0x2204)] = 1
        held = held and differing_places(["ret", "ret"], ["mov\tw2, #0x2", "mov\tw3, #0x3"], {}) == ([0, 1], [0, 1])
        two = built(end="mov\tw2, #0x2", after="mov\tw3, #0x3")
        held = held and compare_execute({"row"}, trap_base, two, "trap_base.a", "trap_base.a", both_runners, "k", False, "lldb")[1] is False
        planted_hits[("cut.run", 0x2204)] = 0
        held = held and compare_execute({"row"}, trap_base, two, "trap_base.a", "trap_base.a", both_runners, "k", False, "lldb")[1] is True
        # AQ414: a region whose only differences are two slot pairs that disagree with each other is counted at both
        # (not read identical by an empty count); executed, it decides; a region made to give no place is refused.
        slots_base = built(end="ldr\tx8, [sp, #0x50]", after="str\tx9, [sp, #0x50]")
        slots_cut = built(end="ldr\tx8, [sp, #0x48]", after="str\tx9, [sp, #0x40]")
        held = held and differing_places(["ldr\tx8, [sp, #0x50]", "str\tx9, [sp, #0x50]"], ["ldr\tx8, [sp, #0x48]", "str\tx9, [sp, #0x40]"], {}) == ([0, 1], [0, 1])
        planted_hits = {(runner, 0x2000): 1 for runner in both_runners}
        lines, decided, _ = compare_execute({"row"}, slots_base, slots_cut, "trap_base.a", "trap_base.a", both_runners, "k", False, "lldb")
        held = held and decided and any("end (reached): DIFFERS, not executed by the kernel's run (0 hits in each runner at 4 place(s)" in line for line in lines)
        planted_hits[("base.run", 0x2204)] = 1
        held = held and not compare_execute({"row"}, slots_base, slots_cut, "trap_base.a", "trap_base.a", both_runners, "k", False, "lldb")[1]
        planted_hits = {(runner, 0x2000): 1 for runner in both_runners}
        real_places, differing_places = differing_places, lambda left, right, frame: ([], [])
        try:
            lines, decided, _ = compare_execute({"row"}, trap_base, two, "trap_base.a", "trap_base.a", both_runners, "k", False, "lldb")
        finally:
            differing_places = real_places
        held = held and not decided and any("gives no instruction to count on either side" in line for line in lines)
    finally:
        _launch = real_launch
    print(f"kernel_code: self-test {'passed' if held else 'FAILED'}: alike, a changed instruction, a longer region, "
          f"a row gone, a kernel judged apart from its file's other kernels (AQ404), an immediate against a stack "
          f"slot (AQ405), and the bytecode renumbered alike, a row gained and a function no longer reached (AQ406), and a routine two calls deep in another member by "
          f"its relocation, a local name by its caller's member, padding alike and a system symbol (AQ407); "
          f"a frame-pointer slot, an adrp's nearest symbol and lldb's lines in the listing; a branch out retargeted, a "
          f"reached region that differs, two rows' disagreeing frame maps, a tail call, a test bit's number and a function's name before its section's "
          f"label (AQ408); a named symbol "
          f"changed, a pool constant changed and a pool label renumbered alike (AQ409); a named table's byte changed, the "
          f"same bytes alike, a pointer table's target changed, a section-relative relocation refused, a table changed in "
          f"another member (AQ412); a trap tail that differs shown "
          f"and not deciding, an epilogue and a routine reached around the trap entry that differ deciding, and an "
          f"object with no trap entry refused; a differing routine and region the run does not execute listed, one it "
          f"executes deciding, a routine the runner lacks and a control with no hit refused; a routine one side alone has counted there beside "
          f"the others (AQ645); a region's later differing instruction executed "
          f"where its first is not (AQ411); two disagreeing slot pairs counted together, and a region with no place refused "
          f"(AQ414); a routine reached by its address, a string two pointers deep and a table that holds itself (AQ415)")
    return held


def judge(kernel, base_text, cut_text, base, cut, base_library, cut_library, runners=None, lldb=None):
    """A kernel's lines, its verdict first, and whether its code is the base's: its bytecode (AQ406), then the
    regions of the rows it runs in either commit and the routines they call."""
    base_listed, cut_listed = functions(base_text), functions(cut_text)
    rows = (kernel_rows(base_listed, kernel) or set()) | (kernel_rows(cut_listed, kernel) or set())
    if "code" in base:
        counted = any("counted slots" in line for name in (reached(cut_listed, kernel) or []) for line in blocks(cut_text).get(name, [])[:1])
        lines, alike, _ = compare_execute(rows, base, cut, base_library, cut_library, runners, kernel, counted, lldb)
    else:
        lines, alike, _, _ = compare(rows, base, cut, base_library, cut_library)
    difference = bytecode_difference(base_text, cut_text, kernel)
    if difference is not None:
        lines[0], alike = "NOT IDENTICAL", False
        lines.insert(1, "  bytecode: DIFFERS, " + difference)
    else:
        lines.insert(1, f"  bytecode: identical, {len(reached(cut_listed, kernel))} function(s) reached")
    return lines, alike


def main(arguments):
    if "--self-test" in arguments:
        return 0 if self_test() else 1
    lldb = next(argument[len("--lldb="):] for argument in arguments if argument.startswith("--lldb="))
    runners = next((argument[len("--runners="):].split(",") for argument in arguments if argument.startswith("--runners=")), None)
    arguments = [argument for argument in arguments if not argument.startswith(("--lldb=", "--runners="))]
    base_program, base_directory, base_path, base_opcodes, base_library = arguments[:5]
    cut_program, cut_directory, cut_path, cut_opcodes, cut_library = arguments[5:10]
    wanted = set(arguments[10:])
    texts = []
    for program, directory in ((base_program, base_directory), (cut_program, cut_directory)):
        text = handler_rows.listing(lldb, program, sorted(glob.glob(os.path.join(directory, "*", "*.pyco"))))
        if text is None:
            return 1
        texts.append(_listing_alone(text))
    base, cut = regions(base_path, base_opcodes, base_library), regions(cut_path, cut_opcodes, cut_library)
    all_alike = True
    for name in sorted(wanted):
        lines, alike = judge(name, texts[0], texts[1], base, cut, base_library, cut_library, runners, lldb)
        all_alike = all_alike and alike
        print(f"kernel_code: {name}: {lines[0]}")
        for line in lines[1:]:
            print(line)
    return 0 if all_alike and self_test() else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
