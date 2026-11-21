#!/usr/bin/env python3
# tools/verification/format_check.py: the saved format's version against its fingerprint (AQ378, plans/006-abstraction 01
# R4). block.h records `_FINGERPRINT`, which a static_assert holds to the fingerprint of everything a saved program's
# meaning hangs on, so a change of meaning fails the build until the recorded value is brought up to date. The assert
# alone lets that value change with `_VERSION` forgotten, as 005/07-2 and 07-3c moved extended codes under version 13;
# so a cut whose recorded fingerprint differs from its base commit's is refused unless its `_VERSION` differs too.
# Usage: python3 -I tools/verification/format_check.py <the cut's block.h> <the base commit's block.h>
#          prints `format: held ...` and exits 0, or `format: REFUSED ...` and exits 1
#        python3 -I tools/verification/format_check.py --self-test
#          plants the forgotten version and the other three pairings, and exits 0 when each is judged as it should be
import re, sys, tempfile, os

VERSION = re.compile(r"^\s*constexpr uint32_t _VERSION = (\d+);", re.M)
FINGERPRINT = re.compile(r"^\s*constexpr uint64_t _FINGERPRINT = (0x[0-9a-fA-F]+)ull;", re.M)


def recorded(text):
    version = VERSION.search(text)
    fingerprint = FINGERPRINT.search(text)
    return (int(version.group(1)) if version else None, int(fingerprint.group(1), 16) if fingerprint else None)


def judge(cut_text, base_text):
    cut_version, cut_fingerprint = recorded(cut_text)
    base_version, base_fingerprint = recorded(base_text)
    if cut_version is None or cut_fingerprint is None:
        return False, "the cut's block.h records no `_VERSION` or no `_FINGERPRINT`"
    if base_fingerprint is None:
        # A base before the fingerprint (7558091 and earlier): the cut must raise the version past the base's.
        held = base_version is not None and cut_version > base_version
        return held, f"the base records no fingerprint; version {base_version} to {cut_version}"
    if cut_fingerprint != base_fingerprint and cut_version == base_version:
        return False, f"the fingerprint changed ({base_fingerprint:#018x} to {cut_fingerprint:#018x}) and the version did not ({cut_version})"
    if cut_version < base_version:
        return False, f"the version went back, {base_version} to {cut_version}"
    if cut_fingerprint == base_fingerprint:
        return True, f"version {cut_version}, fingerprint {cut_fingerprint:#018x}, both the base's" if cut_version == base_version else f"version {base_version} to {cut_version}, fingerprint unchanged"
    return True, f"version {base_version} to {cut_version}, fingerprint {base_fingerprint:#018x} to {cut_fingerprint:#018x}"


def _file(version, fingerprint):
    lines = []
    if version is not None:
        lines.append(f"        constexpr uint32_t _VERSION = {version};")
    if fingerprint is not None:
        lines.append(f"        constexpr uint64_t _FINGERPRINT = {fingerprint:#x}ull; // planted")
    return "\n".join(lines) + "\n"


def self_test():
    cases = [
        ("the forgotten version", _file(14, 0x2), _file(14, 0x1), False),
        ("version and fingerprint both raised", _file(15, 0x2), _file(14, 0x1), True),
        ("nothing changed", _file(14, 0x1), _file(14, 0x1), True),
        ("the version alone raised", _file(15, 0x1), _file(14, 0x1), True),
        ("the version lowered", _file(13, 0x1), _file(14, 0x1), False),
        ("a base before the fingerprint, the version raised", _file(14, 0x1), _file(13, None), True),
        ("a base before the fingerprint, the version kept", _file(13, 0x1), _file(13, None), False),
        ("a cut with no fingerprint", _file(14, None), _file(14, 0x1), False),
    ]
    failures = []
    for name, cut, base, expected in cases:
        held, why = judge(cut, base)
        if held != expected:
            failures.append(f"{name}: judged {'held' if held else 'refused'} ({why})")
    # The real files: the tree's own block.h parses.
    here = os.path.dirname(os.path.abspath(__file__))
    tree = os.path.join(here, "..", "..", "pyco-script", "src", "bytecode", "block.h")
    if None in recorded(open(tree).read()):
        failures.append("the tree's block.h records no `_VERSION` or no `_FINGERPRINT` this tool reads")
    for failure in failures:
        print(f"format_check self-test: FAILED: {failure}")
    if not failures:
        print(f"format_check self-test: passed ({len(cases)} plants and the tree's block.h)")
    return 1 if failures else 0


def main(arguments):
    if arguments == ["--self-test"]:
        return self_test()
    if len(arguments) != 2:
        sys.stderr.write("usage: format_check.py <the cut's block.h> <the base commit's block.h> | --self-test\n")
        return 2
    held, why = judge(open(arguments[0]).read(), open(arguments[1]).read())
    print(f"format: {'held' if held else 'REFUSED'}: {why}")
    return 0 if held else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
