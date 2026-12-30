#!/usr/bin/env python3
# compare_code.py <before build> <after build> [map:<before>=<after>...] [detail]: the object comparison a long fuzz's
# result and a suite's carry by (CLAUDE.md, the user's amendments of 2026-10-29 and the second of 2026-11-03,
# AQ72): every object file in two build directories of one preset, each compared by everything in it a run can depend
# on: every section's bytes but the debug information's, every relocation with its target, and the external symbols,
# the source tree's and the build directory's roots written as fixed tokens (fingerprint_parts, below). An object is
# paired by its path from the build directory, each `map:` (a substring of a before path and what it became, applied
# in order) turning a before path into its after path, and a before symbol's name into its after name, as a rename
# moves objects and renames symbols. A coverage build's mapping (AQ221): `__llvm_covmap` holds the filenames
# zlib-compressed with their roots inside, read out here and compared as names with the roots as tokens, and each
# `__llvm_covfun` record's hash of those untokenized filenames is zeroed, so the same code at two roots compares alike
# on the coverage preset too. Prints a line per object that differs, with the first differing instruction on
# each side and the function holding it, or, where the instructions are alike, the first differing part (a call's
# target, a string, a constant), and every binary of `bin/` that links the object (by the build's own link lines, an
# archive's members included), then each object found on one side alone, then a summary line: `compare_code: <preset>:
# <n> objects, <n> alike, <n> differ, <n> before alone, <n> after alone`. With `detail`, each differing object's
# functions too, each `immediates` or `instructions` (below), with every difference in it. Exits 0 when every object
# is paired and alike, else 1. Reads the build directories and writes nothing.
#
# compare_code.py self-test: the detail's alignment and a function's name at a section's start, checked on lists made
# for them, and the object comparison on objects it compiles for its cases (AQ72); prints `compare_code self-test:
# passed` and exits 0, or names what failed and exits 1.
import difflib
import hashlib
import os
import re
import struct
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


TEMPORARY = re.compile(r"ltmp[0-9]+")


def text_symbols(table):
    # `objdump -t`'s table: each `__TEXT,__text` symbol's name by its address, the assembler's temporary labels left
    # out. objdump heads a function at a section's start with `ltmp0`, the label of the section's start, rather than
    # the function's own symbol at the same address (AQ58).
    names = {}
    for line in table.split("\n"):
        fields = line.split()
        if len(fields) >= 3 and "__TEXT,__text" in fields[1:-1] and not TEMPORARY.fullmatch(fields[-1]):
            names.setdefault(int(fields[0], 16), fields[-1])
    return names


def heading_name(line, names):
    # A disassembly heading's function, `0000000000000000 <name>:`, a temporary label named by the symbol at its
    # address; None for a line that is no heading.
    heading = re.match(r"^([0-9a-f]+) <(.*)>:$", line)
    if not heading:
        return None
    name = heading.group(2)
    return names.get(int(heading.group(1), 16), name) if TEMPORARY.fullmatch(name) else name


def symbol_names(path):
    return text_symbols(subprocess.run(["xcrun", "objdump", "-t", path], capture_output=True, text=True).stdout)


def instruction_at(path, offset):
    # The object's own disassembly, the line at the section offset and the function it lies in.
    output = subprocess.run(["xcrun", "objdump", "-d", "--section=__text", path], capture_output=True, text=True).stdout
    names = symbol_names(path)
    function = "?"
    for line in output.split("\n"):
        heading = heading_name(line, names)
        if heading is not None:
            function = heading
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
    names = symbol_names(path)
    found = []
    for line in output.split("\n"):
        heading = heading_name(line, names)
        if heading is not None:
            found.append((heading, []))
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


# ---- an object's comparison (AQ72): everything in it a run can depend on ----
#
# `__TEXT,__text` alone cannot tell `foo()` from `bar()`: in an object file a call's instruction holds no target, its
# relocation does, and a string or a constant table is in a section of its own. So an object is read as Mach-O and
# compared by every section's bytes but the debug information's, its relocations with their targets, and its external
# symbols; the source tree's and the build directory's roots written as fixed tokens, so the same code built at two
# roots compares alike; a string or a literal by its content, never by its label's number, which shifts when a string
# is added before it. A rename's maps apply to names alone.

_MH_MAGIC_64 = 0xFEEDFACF
_LC_SEGMENT_64 = 0x19
_LC_SYMTAB = 0x2
_ZEROFILL = (0x1, 0xC, 0x12)            # S_ZEROFILL, S_GB_ZEROFILL, S_THREAD_LOCAL_ZEROFILL
_CSTRINGS = 0x2                          # S_CSTRING_LITERALS
_LITERALS = {0x3: 4, 0x4: 8, 0xE: 16}    # S_4BYTE_, S_8BYTE_, S_16BYTE_LITERALS
_ARM64_RELOC_UNSIGNED = 0
_ARM64_RELOC_ADDEND = 10


class Unmodelled(Exception):
    # A relocation the comparison does not model, or an object that is no Mach-O one, as the bitcode that a link-time
    # optimization's compile writes: the object is not comparable, so nothing carries on it (AQ72, AQ794).
    pass


# How many relocations met each way of naming a target, for the design's count over whole builds (AQ72's ruling 2).
TARGET_COUNTS = {}


def _counted(way):
    TARGET_COUNTS[way] = TARGET_COUNTS.get(way, 0) + 1


def _private(name):
    # The assembler's private labels and section-start labels, which name no function and are renumbered freely.
    return name.startswith(("l", "L")) or re.fullmatch(r"ltmp[0-9]+", name) is not None


def macho(data):
    # A 64-bit Mach-O object's sections, each with its bytes and relocations, and its symbols, by the format's own
    # structures (mach-o/loader.h, nlist.h, reloc.h).
    if len(data) < 32 or struct.unpack_from("<I", data, 0)[0] != _MH_MAGIC_64:
        raise Unmodelled("not a 64-bit Mach-O object")
    _, _, _, _, count, _, _, _ = struct.unpack_from("<IiiIIIII", data, 0)
    sections = []
    symbols = []
    at = 32
    for _ in range(count):
        command, size = struct.unpack_from("<II", data, at)
        if command == _LC_SEGMENT_64:
            section_count = struct.unpack_from("<I", data, at + 64)[0]
            for index in range(section_count):
                base = at + 72 + 80 * index
                name, segment = (data[base:base + 16].rstrip(b"\0").decode(), data[base + 16:base + 32].rstrip(b"\0").decode())
                address, length, offset, _, relocations_at, relocation_count, flags = struct.unpack_from("<QQIIIII", data, base + 32)
                kind = flags & 0xFF
                contents = b"" if kind in _ZEROFILL else data[offset:offset + length]
                relocations = []
                for number in range(relocation_count):
                    place, info = struct.unpack_from("<iI", data, relocations_at + 8 * number)
                    relocations.append({"place": place, "symbol": info & 0xFFFFFF, "pcrel": (info >> 24) & 1, "length": (info >> 25) & 3, "extern": (info >> 27) & 1, "type": info >> 28})
                sections.append({"segment": segment, "name": name, "address": address, "size": length, "kind": kind, "bytes": contents, "relocations": relocations})
        elif command == _LC_SYMTAB:
            table_at, symbol_count, strings_at, _ = struct.unpack_from("<IIII", data, at + 8)
            for number in range(symbol_count):
                name_at, kind, section, _, value = struct.unpack_from("<IBBHQ", data, table_at + 16 * number)
                end = data.index(b"\0", strings_at + name_at)
                symbols.append({"name": data[strings_at + name_at:end].decode(errors="replace"), "kind": kind, "section": section, "value": value})
        at += size
    return sections, symbols


def _rooted(contents, roots):
    # The roots, longest first so a build directory inside the source tree goes first, written as fixed tokens.
    for root, token in sorted(roots, key=lambda pair: -len(pair[0])):
        contents = contents.replace(root.encode(), token.encode())
    return contents


def _renamed(name, maps):
    for old, new in maps:
        name = name.replace(old, new)
    return name


def _covfun_without_filenames_refs(contents):
    # LLVM's coverage function records (format version 6): NameRef (8 bytes), DataLen (4), FuncHash (8), FilenamesRef
    # (8), then DataLen bytes of mapping, each record padded to 8 but the last. FilenamesRef is a hash of the
    # untokenized filenames, so it is zeroed; the filenames are compared from `__llvm_covmap`. A section that does
    # not read as records is left as it is, so it differs where it would.
    out = bytearray(contents)
    offset = 0
    while offset < len(out):
        if offset + 28 > len(out):
            return contents
        end = offset + 28 + struct.unpack_from("<I", out, offset + 8)[0]
        if end > len(out):
            return contents
        out[offset + 20:offset + 28] = bytes(8)
        offset = len(out) if end == len(out) else (end + 7) & ~7
    return bytes(out)


def _leb128(data, offset):
    value = 0
    shift = 0
    while offset < len(data):
        byte = data[offset]
        offset += 1
        value |= (byte & 0x7F) << shift
        shift += 7
        if byte < 0x80:
            return value, offset
    raise ValueError("an unterminated LEB128")


def _covmap_part(name, contents, roots):
    # The coverage mapping's header (NRecords, FilenamesSize, CoverageSize, Version, 4 bytes each), then the filenames:
    # their count, the uncompressed and the compressed sizes (LEB128), and the blob, zlib-compressed when the compressed
    # size is not 0; in it each filename is a LEB128 length and its bytes. The part holds the header's fields and the
    # names with their roots as tokens, their lengths left out, so two roots of any lengths compare alike; None when the
    # section does not read so, and then its raw bytes are compared.
    import zlib
    try:
        n_records, filenames_size, coverage_size, version = struct.unpack_from("<IIII", contents, 0)
        count, offset = _leb128(contents, 16)
        uncompressed, offset = _leb128(contents, offset)
        compressed, offset = _leb128(contents, offset)
        blob = zlib.decompress(contents[offset:offset + compressed]) if compressed else contents[offset:offset + uncompressed]
        # The section ends with the blob, then at most 7 zero bytes of alignment.
        padding = contents[offset + (compressed or uncompressed):]
        if len(blob) != uncompressed or len(padding) >= 8 or padding != bytes(len(padding)):
            return None
        names = []
        at = 0
        for _ in range(count):
            length, at = _leb128(blob, at)
            names.append(_rooted(blob[at:at + length], roots))
            at += length
        if at != len(blob):
            return None
    except (struct.error, ValueError, zlib.error):
        return None
    return ("covmap", *name, n_records, coverage_size, version, tuple(names))


def fingerprint_parts(path, roots=(), maps=()):
    # The object as a list of parts, each a tuple, equal for two objects exactly when nothing a run can depend on
    # differs: each section (debug information left out), its relocations, and the external symbols.
    sections, symbols = macho(open(path, "rb").read())
    defined = {}
    for symbol in symbols:
        if symbol["kind"] & 0xE0 == 0 and symbol["kind"] & 0x0E == 0x0E and symbol["section"] > 0:
            defined.setdefault(symbol["section"], []).append(symbol)
    for listed in defined.values():
        listed.sort(key=lambda symbol: symbol["value"])

    def region(number, address):
        # What lies at `address` in section `number`: a C string to its end, else the bytes to the next symbol.
        section = sections[number - 1]
        start = address - section["address"]
        if section["kind"] in _ZEROFILL:
            return ("zerofill", section["segment"], section["name"], start)
        if section["kind"] == _CSTRINGS:
            end = section["bytes"].find(b"\0", start)
            return ("string", _rooted(section["bytes"][start:end if end >= 0 else None], roots))
        following = [symbol["value"] for symbol in defined.get(number, []) if symbol["value"] > address]
        end = (min(following) if following else section["address"] + section["size"]) - section["address"]
        return ("bytes", section["segment"], section["name"], _rooted(section["bytes"][start:end], roots))

    def target(relocation, section):
        if relocation["type"] == _ARM64_RELOC_ADDEND:
            if relocation["extern"]:
                _counted("unmodelled")
                raise Unmodelled(f"an ADDEND relocation marked extern at {section['segment']},{section['name']}+{relocation['place']:#x}")
            _counted("addend")
            return ("addend", relocation["symbol"])
        if relocation["extern"]:
            symbol = symbols[relocation["symbol"]]
            local = not symbol["kind"] & 0x01 and symbol["section"] > 0
            if local and (_private(symbol["name"]) or sections[symbol["section"] - 1]["kind"] in (_CSTRINGS, *_LITERALS)):
                _counted("content")
                return ("content", region(symbol["section"], symbol["value"]))
            _counted("symbol")
            return ("symbol", _renamed(symbol["name"], maps))
        # A section-relative relocation: the address it holds, read from the slot, named by what lies there.
        if relocation["type"] == _ARM64_RELOC_UNSIGNED and relocation["length"] in (2, 3):
            _counted(f"at, {4 << (relocation['length'] - 2)} bytes")
            address = struct.unpack_from("<Q" if relocation["length"] == 3 else "<I", section["bytes"], relocation["place"])[0]
            return ("at", region(relocation["symbol"], address))
        _counted("unmodelled")
        raise Unmodelled(f"a section-relative relocation of kind {relocation['type']}, length {relocation['length']}, at {section['segment']},{section['name']}+{relocation['place']:#x}")

    parts = []
    for section in sections:
        if section["segment"] == "__DWARF":
            continue
        contents = bytearray(section["bytes"])
        for relocation in section["relocations"]:
            # A slot that holds an address within this object: its address is the layout's, its target is named.
            if not relocation["extern"] and relocation["type"] == _ARM64_RELOC_UNSIGNED and relocation["length"] in (2, 3):
                width = 8 if relocation["length"] == 3 else 4
                contents[relocation["place"]:relocation["place"] + width] = bytes(width)
        name = (section["segment"], section["name"])
        covmap = _covmap_part(name, bytes(contents), roots) if name == ("__LLVM_COV", "__llvm_covmap") else None
        if name == ("__LLVM_COV", "__llvm_covfun"):
            contents = bytearray(_covfun_without_filenames_refs(bytes(contents)))
        if covmap is not None:
            parts.append(covmap)
        elif section["kind"] in _ZEROFILL:
            parts.append(("zerofill", *name, section["size"]))
        elif section["kind"] == _CSTRINGS:
            parts.append(("strings", *name, tuple(sorted(_rooted(bytes(contents), roots).split(b"\0")))))
        elif section["kind"] in _LITERALS:
            width = _LITERALS[section["kind"]]
            parts.append(("literals", *name, tuple(sorted(bytes(contents[index:index + width]) for index in range(0, len(contents), width)))))
        else:
            parts.append(("section", *name, _rooted(bytes(contents), roots)))
        for relocation in sorted(section["relocations"], key=lambda item: (item["place"], item["type"])):
            parts.append(("relocation", *name, relocation["place"], relocation["type"], relocation["pcrel"], relocation["length"], target(relocation, section)))
    for symbol in symbols:
        if symbol["kind"] & 0xE0:
            continue
        if symbol["kind"] & 0x01:
            where = sections[symbol["section"] - 1]["name"] if symbol["section"] > 0 else "undefined"
            parts.append(("external", _renamed(symbol["name"], maps), where))
        # Every defined symbol by its place in its section, external or local, so two functions whose names are
        # swapped differ though their bytes and relocations are alike; a private label, and a symbol in a string or
        # literal section, go by content, as their references do.
        if symbol["kind"] & 0x0E == 0x0E and symbol["section"] > 0:
            section = sections[symbol["section"] - 1]
            if not _private(symbol["name"]) and section["kind"] not in (_CSTRINGS, *_LITERALS) and section["segment"] != "__DWARF":
                parts.append(("defined", _renamed(symbol["name"], maps), section["segment"], section["name"], symbol["value"] - section["address"]))
    return sorted(parts, key=repr)


def fingerprint(path, roots=(), maps=()):
    return hashlib.sha256(repr(fingerprint_parts(path, roots, maps)).encode()).hexdigest()


def build_roots(build_root):
    # A build directory's roots as tokens: its own, and its source tree's, from the CMake cache.
    roots = [(os.path.abspath(build_root), "<BUILD>")]
    cache = os.path.join(build_root, "CMakeCache.txt")
    if os.path.exists(cache):
        for line in open(cache, encoding="utf-8", errors="replace"):
            if line.startswith("CMAKE_HOME_DIRECTORY:"):
                roots.append((line.split("=", 1)[1].strip(), "<SOURCE>"))
    return roots


def link_line(root, binary):
    # The link command of `bin/<binary>` in the build directory `root`, its roots as tokens: its flags, its order and
    # its runtimes are what it runs as much as its objects are.
    for directory, _, names in os.walk(root):
        if "link.txt" in names and os.path.basename(directory) == f"{binary}.dir":
            text = open(os.path.join(directory, "link.txt"), encoding="utf-8").read().encode()
            return _rooted(text, build_roots(root)).decode()
    return None


def link_lines(root):
    # Every binary of bin/ and its link line's inputs, and each archive's members by the archive's own link line. A
    # link line runs from the directory that holds its CMakeFiles/.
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
            # Its members; the archive itself appears again on the ranlib line after `ar`.
            archives[inputs[0]] = [item for item in inputs[1:] if item.endswith(".o")]
    return executables, archives


def linked_by(root, lines=None, maps=True):
    # Every binary of bin/ and the objects it links: its link line's objects, and each archive's members, those the
    # binary's map loaded when it has one and `maps` (AQ85), read afresh each time, since a row's edit may change what
    # loads.
    executables, archives = lines if lines is not None else link_lines(root)
    linking = {}
    for executable, inputs in executables.items():
        loaded = _loaded_members(os.path.join(root, executable + ".map")) if maps else None
        for item in inputs:
            for member in archives.get(item, [item]):
                # An archive's member the linker's map says it never loaded is no part of the binary; without a map
                # every member counts, which errs toward a rerun.
                if item in archives and loaded is not None and os.path.basename(member) not in loaded:
                    continue
                linking.setdefault(member, []).append(os.path.basename(executable))
    return linking


def _loaded_members(path):
    # The archive members a linker's map lists among its object files, by name, `lib.a(name.o)` read as `name.o`; None
    # when there is no map. ld64 writes `[  n] /path/lib.a(name.o)` under `# Object files:`, GNU ld `lib.a(name.o)`
    # where it loads one.
    if not os.path.exists(path):
        return None
    members = set()
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            if line.startswith("# Sections:") or line.startswith("# Symbols:"):
                break
            found = re.search(r"\.a\(([^()]+\.o)\)", line)
            if found:
                members.add(found.group(1))
    return members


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
    # A function at the section's start named by its own symbol, not by `ltmp0` (AQ58); another heading as it is.
    table = ("0000000000000000 l     F __TEXT,__text ltmp0\n"
             "0000000000000108 l     F __TEXT,__text __ZN12_GLOBAL__N_18_skippedEPKc\n"
             "0000000000000000 g     F __TEXT,__text __Z5firstv\n"
             "0000000000000000 l     O __DATA,__data ltmp1\n"
             "0000000000000000         *UND* __Z6calledv\n")
    names = text_symbols(table)
    named = [heading_name(line, names) for line in ["0000000000000000 <ltmp0>:", "0000000000000108 <__ZN12_GLOBAL__N_18_skippedEPKc>:", "  4: ret"]]
    if named != ["__Z5firstv", "__ZN12_GLOBAL__N_18_skippedEPKc", None]:
        failures.append(f"the section's first function named {named}")
    failures += _object_self_test()
    for failure in failures:
        print(f"compare_code self-test: FAILED: {failure}")
    print("compare_code self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 0 if not failures else 1


def _object_self_test():
    # AQ72's cases on objects compiled for them (clang, -O1, a few lines each, in a directory of their own): a call
    # retargeted, a constant table's entry changed and a string changed each differ though the first's __text is
    # alike; the same source at two roots of unequal length is alike with the roots as tokens and differs without
    # them; a string's label renumbered is alike, and a string added before others leaves the others' references alike.
    import shutil
    import tempfile
    failures = []
    directory = tempfile.mkdtemp(prefix="compare_code_self_test_")

    def built(name, source, where=None, extra=()):
        folder = os.path.join(directory, where) if where else directory
        os.makedirs(folder, exist_ok=True)
        source_path = os.path.join(folder, name + ".c")
        open(source_path, "w").write(source)
        object_path = os.path.join(folder, name + ".o")
        subprocess.run(["xcrun", "clang", "-c", "-O1", *extra, source_path, "-o", object_path], check=True, capture_output=True)
        return object_path

    swapped_source = "int %s(void) { return 1; } int %s(void) { return 2; }\n"
    foo_first, bar_first = built("foo_first", swapped_source % ("foo", "bar")), built("bar_first", swapped_source % ("bar", "foo"))
    if text_section(foo_first) != text_section(bar_first):
        failures.append("the swapped functions' __text differs, so the case shows nothing")
    if fingerprint(foo_first) == fingerprint(bar_first):
        failures.append("two functions whose names were swapped compared alike")
    calls_foo = built("calls_foo", "void foo(void); void bar(void); void f(void) { foo(); }\n")
    calls_bar = built("calls_bar", "void foo(void); void bar(void); void f(void) { bar(); }\n")
    if text_section(calls_foo) != text_section(calls_bar):
        failures.append("the retargeted call's __text differs, so the case shows nothing")
    if fingerprint(calls_foo) == fingerprint(calls_bar):
        failures.append("a call retargeted compared alike")
    table = "const int t[3] = {1, 2, %d}; int g(int i) { return t[i]; }\n"
    if fingerprint(built("table_3", table % 3)) == fingerprint(built("table_4", table % 4)):
        failures.append("a constant table's entry changed compared alike")
    text = 'const char *s(void) { return "%s"; }\n'
    if fingerprint(built("string_abc", text % "abc")) == fingerprint(built("string_abd", text % "abd")):
        failures.append("a string changed compared alike")
    named = "const char *w(void) { return __FILE__; }\n"
    short_root, long_root = os.path.join(directory, "a"), os.path.join(directory, "a_root_whose_path_is_longer")
    short_object, long_object = built("file", named, "a"), built("file", named, "a_root_whose_path_is_longer")
    if fingerprint(short_object, [(short_root, "<SOURCE>")]) != fingerprint(long_object, [(long_root, "<SOURCE>")]):
        failures.append("the same source at two roots compared different")
    if fingerprint(short_object) == fingerprint(long_object):
        failures.append("two roots compared alike without their tokens, so the case shows nothing")
    # AQ221: the same source built with the coverage mapping at two roots of one length is alike with the roots as
    # tokens (the compressed filenames read out, the records' filenames hash zeroed), differs without them, and a
    # function changed still differs.
    coverage = ["-fprofile-instr-generate", "-fcoverage-mapping"]
    covered = "int covered(int x) { if (x > %d) { return 1; } return 0; }\n"
    root_a, root_b = os.path.join(directory, "cov_a"), os.path.join(directory, "cov_b")
    cov_a, cov_b = built("covered", covered % 1, "cov_a", coverage), built("covered", covered % 1, "cov_b", coverage)
    if not any(part[0] == "covmap" for part in fingerprint_parts(cov_a, [(root_a, "<SOURCE>")])):
        failures.append("the coverage build's mapping did not read as a covmap part, so the case shows nothing")
    if fingerprint(cov_a, [(root_a, "<SOURCE>")]) != fingerprint(cov_b, [(root_b, "<SOURCE>")]):
        failures.append("the same source with the coverage mapping at two roots compared different")
    if fingerprint(cov_a) == fingerprint(cov_b):
        failures.append("two roots with the coverage mapping compared alike without their tokens, so the case shows nothing")
    cov_changed = built("covered", covered % 2, "cov_c", coverage)
    if fingerprint(cov_a, [(root_a, "<SOURCE>")]) == fingerprint(cov_changed, [(os.path.join(directory, "cov_c"), "<SOURCE>")]):
        failures.append("a function changed under the coverage mapping compared alike")
    three = 'const char *a(void) { return "one"; } const char *b(void) { return "two"; } const char *c(void) { return "three"; }\n'
    numbered = built("numbered", three)
    data = open(numbered, "rb").read()
    if data.count(b"l_.str.1\0") != 1 or data.count(b"l_.str.2\0") != 1:
        failures.append("the numbered object has no labels l_.str.1 and l_.str.2 to swap")
    else:
        swapped = os.path.join(directory, "swapped.o")
        open(swapped, "wb").write(data.replace(b"l_.str.1\0", b"l_.str.X\0").replace(b"l_.str.2\0", b"l_.str.1\0").replace(b"l_.str.X\0", b"l_.str.2\0"))
        if fingerprint(numbered) != fingerprint(swapped):
            failures.append("a string's label renumbered compared different")
    added = built("added", 'const char *z(void) { return "zero"; } ' + three)
    references = [part for part in fingerprint_parts(numbered) if part[0] == "relocation" and part[-1][0] == "content"]
    added_references = [part[-1] for part in fingerprint_parts(added) if part[0] == "relocation" and part[-1][0] == "content"]
    if not references or not all(part[-1] in added_references for part in references):
        failures.append("a string added before the others changed their references' targets")
    # A linker's map (AQ85): ld64's object files read up to its sections, a member of each archive named, the suite's
    # own objects and the synthesized one not; no map is None, every member then counted.
    with open(os.path.join(directory, "suite.map"), "w") as file:
        file.write("# Path: ../bin/suite\n# Object files:\n[  0] linker synthesized\n[  1] CMakeFiles/suite.dir/run.cpp.o\n[  2] ../lib/libpyco_script.a(lexer.cpp.o)\n"
                   "[  3] ../lib/libpyco-script-test.a(test.cpp.o)\n# Sections:\n# Address Size Segment Section\n0x1 0x2 __TEXT __text ../lib/libpyco_script.a(vm.cpp.o)\n")
    loaded = _loaded_members(os.path.join(directory, "suite.map"))
    if loaded != {"lexer.cpp.o", "test.cpp.o"}:
        failures.append(f"a map's loaded members read as {sorted(loaded) if loaded is not None else None}")
    if _loaded_members(os.path.join(directory, "absent.map")) is not None:
        failures.append("no map read as one")
    shutil.rmtree(directory)
    return failures


def _shown(part):
    return "nothing" if part is None else repr(part)[:200]


def compare(before_root, after_root, maps, detail):
    def mapped(path):
        for old, new in maps:
            path = path.replace(old, new)
        return path

    before = objects(before_root)
    after = set(objects(after_root))
    before_roots = build_roots(before_root)
    after_roots = build_roots(after_root)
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
        try:
            old_parts = fingerprint_parts(os.path.join(before_root, path), before_roots, maps)
            new_parts = fingerprint_parts(os.path.join(after_root, counterpart), after_roots)
        except Unmodelled as why:
            differ += 1
            print(f"NOT COMPARABLE {counterpart}: {why}, so it counts as differing")
            continue
        if old_parts == new_parts:
            alike += 1
            continue
        differ += 1
        old_words = text_section(os.path.join(before_root, path))
        new_words = text_section(os.path.join(after_root, counterpart))
        if old_words == new_words:
            # The instructions alike, so the difference is a relocation's target, a string, a constant or a symbol.
            first = next((old, new) for old, new in zip(old_parts + [None], new_parts + [None]) if old != new)
            print(f"DIFFERS {counterpart}: its __text alike, but {_shown(first[0])} before against {_shown(first[1])} after; "
                  f"linked by {', '.join(sorted(set(linking.get(counterpart, [])))) or 'no binary'}")
            continue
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


if __name__ == "__main__":
    if sys.argv[1:] == ["self-test"]:
        sys.exit(self_test())
    sys.exit(compare(os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]),
                     [argument[4:].split("=", 1) for argument in sys.argv[3:] if argument.startswith("map:")], "detail" in sys.argv[3:]))
