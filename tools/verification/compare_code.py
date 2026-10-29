#!/usr/bin/env python3
# compare_code.py <before build> <after build> [map:<before>=<after>...] [detail]: the object-code comparison a long
# fuzz's result carries by (CLAUDE.md, the user's amendment of 2026-10-29): every object file's `__TEXT,__text`, byte for
# byte, in two build directories of one preset. Names, strings, paths and debug information may differ; calls are
# relocations in an object file, so a renamed symbol changes no instruction byte. An object is paired by its path from
# the build directory, each `map:` (a substring of a before path and what it became, applied in order) turning a before
# path into its after path, as a rename moves objects. Prints a line per object whose code differs, with the first
# differing instruction on each side, the function holding it and every binary of `bin/` that links the object (by the
# build's own link lines, an archive's members included), then each object found on one side alone, then a summary
# line: `compare_code: <preset>: <n> objects, <n> alike, <n> differ, <n> before alone, <n> after alone`. With `detail`,
# each differing object's functions too, each `immediates` or `instructions` (below), with every difference in it.
# Exits 0 when every object is paired and alike, else 1. Reads the build directories and writes nothing.
#
# compare_code.py self-test: the detail's alignment checked on instruction lists made for it, without a build; prints
# `compare_code self-test: passed` and exits 0, or names what failed and exits 1.
import difflib
import os
import re
import subprocess
import sys

IMMEDIATE = re.compile(r"#-?(?:0x[0-9a-f]+|[0-9]+)")


def objects(root):
    found = []
    for directory, _, names in os.walk(root):
        found += [os.path.relpath(os.path.join(directory, name), root) for name in names if name.endswith(".o")]
    return sorted(found)


def text_section(path):
    # otool prints the section's bytes as words after each address; the words alone are compared.
    output = subprocess.run(["otool", "-s", "__TEXT", "__text", path], capture_output=True, text=True, check=True).stdout
    words = []
    for line in output.split("\n")[2:]:
        words += line.split()[1:]
    return words


def first_difference(before, after):
    for index in range(min(len(before), len(after))):
        if before[index] != after[index]:
            return index
    return min(len(before), len(after))


def instruction_at(path, offset):
    # The object's own disassembly, the line at the section offset and the function it lies in.
    output = subprocess.run(["xcrun", "objdump", "-d", "--section=__text", path], capture_output=True, text=True).stdout
    function = "?"
    for line in output.split("\n"):
        heading = re.match(r"^[0-9a-f]+ <(.*)>:$", line)
        if heading:
            function = heading.group(1)
            continue
        at = re.match(r"^\s*([0-9a-f]+):\s*(.*)$", line)
        if at and int(at.group(1), 16) == offset:
            return function, " ".join(at.group(2).split())
    return function, "(past the section's end)"


def functions(path):
    # The object's disassembly as a list of (function, instructions): each instruction without its address or bytes,
    # a branch target's symbol and every `;` comment left out, so only the instruction and its operands remain, and a
    # PC-relative target written `<target>`: it moves whenever code before it grows, which the diff shows where it grew.
    output = subprocess.run(["xcrun", "objdump", "-d", "--no-show-raw-insn", "--section=__text", path], capture_output=True, text=True).stdout
    found = []
    for line in output.split("\n"):
        heading = re.match(r"^[0-9a-f]+ <(.*)>:$", line)
        if heading:
            found.append((heading.group(1), []))
            continue
        at = re.match(r"^\s*[0-9a-f]+:\s*(.*)$", line)
        if at and found:
            instruction = " ".join(re.sub(r"\s*;.*$", "", re.sub(r"\s*<[^>]*>", "", at.group(1))).split())
            instruction = re.sub(r"^(b|bl|b\.\w+|cbn?z|tbn?z|adrp?)( .*?)?(0x[0-9a-f]+)$", r"\1\2<target>", instruction)
            found[-1][1].append(instruction)
    return found


def function_differences(old_code, new_code):
    # One function's differences, its instructions aligned with every immediate masked, the mnemonic and registers
    # alone (AQ56): a `__LINE__` stepping through repeated checks then pairs each check with itself, where aligning
    # the instructions as they are would pair one check with the next and leave the ends as a run removed and one added.
    # Returns the function's kind, `immediates` when the masked sequences are equal, else `instructions`, and each
    # difference: an immediate at its aligned position, or a run of instructions replaced, removed or added.
    differences = []
    masked_old = [IMMEDIATE.sub("#N", instruction) for instruction in old_code]
    masked_new = [IMMEDIATE.sub("#N", instruction) for instruction in new_code]
    kind = "immediates"
    for tag, old_from, old_to, new_from, new_to in difflib.SequenceMatcher(None, masked_old, masked_new, autojunk=False).get_opcodes():
        if tag == "equal":
            for offset in range(old_to - old_from):
                if old_code[old_from + offset] != new_code[new_from + offset]:
                    differences.append(f"+{old_from + offset}: immediate `{old_code[old_from + offset]}` against `{new_code[new_from + offset]}`")
        else:
            kind = "instructions"
            differences.append(f"+{old_from}: {tag} `{'; '.join(old_code[old_from:old_to])}` against `{'; '.join(new_code[new_from:new_to])}`")
    return kind, differences


def every_difference(old_path, new_path):
    # Functions paired in their order, which a rename keeps; each that differs, with its kind and its differences.
    lines = []
    old_functions = functions(old_path)
    new_functions = functions(new_path)
    if len(old_functions) != len(new_functions):
        lines.append(f"    {len(old_functions)} functions before, {len(new_functions)} after")
    for (old_name, old_code), (_, new_code) in zip(old_functions, new_functions):
        kind, differences = function_differences(old_code, new_code)
        if differences:
            lines.append(f"    {old_name}: {kind}, {len(old_code)} instructions before, {len(new_code)} after")
            lines += [f"      {difference}" for difference in differences]
    return lines


def linked_by(root):
    # Every binary of bin/ and the objects it links: its link line's objects, and each archive's members by the
    # archive's own link line. A link line runs from the directory that holds its CMakeFiles/.
    archives = {}
    executables = {}
    for directory, _, names in os.walk(root):
        if "link.txt" not in names:
            continue
        working = os.path.dirname(os.path.dirname(directory))
        with open(os.path.join(directory, "link.txt")) as file:
            tokens = [token.strip('"') for line in file for token in line.split()]
        inputs = [os.path.relpath(os.path.normpath(os.path.join(working, token)), root) for token in tokens if token.endswith(".o") or token.endswith(".a")]
        output = tokens[tokens.index("-o") + 1] if "-o" in tokens else None
        if output:
            executables[os.path.relpath(os.path.normpath(os.path.join(working, output)), root)] = inputs
        elif len(tokens) > 2 and tokens[1] == "qc":
            archives[inputs[0]] = inputs[1:]
    linking = {}
    for executable, inputs in executables.items():
        for item in inputs:
            for member in archives.get(item, [item]):
                linking.setdefault(member, []).append(os.path.basename(executable))
    return linking


def self_test():
    # Three checks in a row, each passing its `__LINE__`, moved one line down: aligned as they are, the first check's
    # block would pair with nothing and the last's be added; masked, each pairs with itself, three immediates.
    failures = []
    check = ["mov x0, x19", "mov w1, #0x1", "mov x2, x20", "mov w3, #{}", "bl <target>"]
    stepped_old = [line.format(hex(31 + index)) for index in range(3) for line in check]
    stepped_new = [line.format(hex(32 + index)) for index in range(3) for line in check]
    kind, differences = function_differences(stepped_old, stepped_new)
    if kind != "immediates" or len(differences) != 3 or not all(": immediate `mov w3, #" in difference for difference in differences):
        failures.append(f"a stepped __LINE__ gave {kind}, {differences}")
    # An instruction added is a difference of instructions, found where it was added, and an immediate beside it still
    # one of its own.
    plain_old = ["stp x29, x30, [sp, #-0x10]!", "mov x29, sp", "mov w0, #0x12", "bl <target>", "ldp x29, x30, [sp], #0x10", "ret"]
    grown_new = plain_old[:2] + ["add x2, x20, #0x10"] + ["mov w0, #0x19"] + plain_old[3:]
    kind, differences = function_differences(plain_old, grown_new)
    if kind != "instructions" or differences != ["+2: insert `` against `add x2, x20, #0x10`", "+2: immediate `mov w0, #0x12` against `mov w0, #0x19`"]:
        failures.append(f"an added instruction gave {kind}, {differences}")
    # The same instructions are no difference.
    kind, differences = function_differences(stepped_old, list(stepped_old))
    if kind != "immediates" or differences:
        failures.append(f"the same instructions gave {kind}, {differences}")
    for failure in failures:
        print(f"compare_code self-test: FAILED: {failure}")
    print("compare_code self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 0 if not failures else 1


def compare(before_root, after_root, maps, detail):
    def mapped(path):
        for old, new in maps:
            path = path.replace(old, new)
        return path

    before = objects(before_root)
    after = set(objects(after_root))
    linking = linked_by(after_root)
    preset = os.path.basename(after_root)
    alike = 0
    differ = 0
    before_alone = []
    for path in before:
        counterpart = mapped(path)
        if counterpart not in after:
            before_alone.append(path)
            continue
        after.discard(counterpart)
        old_words = text_section(os.path.join(before_root, path))
        new_words = text_section(os.path.join(after_root, counterpart))
        if old_words == new_words:
            alike += 1
            continue
        differ += 1
        offset = first_difference(old_words, new_words) * 4
        old_function, old_instruction = instruction_at(os.path.join(before_root, path), offset)
        new_function, new_instruction = instruction_at(os.path.join(after_root, counterpart), offset)
        print(f"DIFFERS {counterpart}: {len(old_words) * 4} bytes before, {len(new_words) * 4} after; at 0x{offset:x} "
              f"`{old_instruction}` in {old_function} against `{new_instruction}` in {new_function}; "
              f"linked by {', '.join(sorted(set(linking.get(counterpart, [])))) or 'no binary'}")
        if detail:
            for line in every_difference(os.path.join(before_root, path), os.path.join(after_root, counterpart)):
                print(line)
    for path in before_alone:
        print(f"BEFORE ALONE {path}")
    for path in sorted(after):
        print(f"AFTER ALONE {path}")
    print(f"compare_code: {preset}: {len(before)} objects, {alike} alike, {differ} differ, {len(before_alone)} before alone, {len(after)} after alone")
    return 0 if differ == 0 and not before_alone and not after else 1


if sys.argv[1:] == ["self-test"]:
    sys.exit(self_test())
sys.exit(compare(os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]),
                 [argument[4:].split("=", 1) for argument in sys.argv[3:] if argument.startswith("map:")], "detail" in sys.argv[3:]))
