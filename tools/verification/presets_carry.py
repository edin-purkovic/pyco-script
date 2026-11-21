#!/usr/bin/env python3
# tools/verification/presets_carry.py: a preset's suite carried from an earlier presets run when its code is the same
# (plans/005-data 12, "Narrowed": the milestone's presets carry each suite whose objects compare alike with those of
# stage 11's last half, by AQ72's comparison; plans/005-data 11 R13). A suite's entry is carry.py's for a row, its key
# `<preset>/<suite>` and its kind the preset's: the binary's link line and every object it links by compare_code.py's
# fingerprint, the run-time inputs its build's -D paths name, the toolchain, its arguments, and the variables a test
# binary reads (sanitizers', the allocator's, PYCO_SCRIPT_*), with presets.sh and lldb_verdict.sh's digest as its
# harness. A presets run's suites run on fresh seeds, so an entry holds none: what carries is a run of the same code on
# the same inputs, which the ruling takes as the same check. Only a passed run carries; any difference, or an entry
# that cannot be made (carry.Uncomparable), runs the suite.
# Usage, from the tree the presets run in (presets.sh does it with PRESETS_CARRY and PRESETS_STORE):
#   python3 -I presets_carry.py check <store> <build dir> <preset> <suite> [argument...]
#     exits 0 and prints `CARRIED from <label> (<why>): passed` when the store's entry is alike and passed; else 1, why
#   python3 -I presets_carry.py record <store> <build dir> <preset> <suite> <verdict> <label> [argument...]
#   python3 -I presets_carry.py --self-test
# PRESETS_HARNESS_ALIKE=<digest> (the auditor's ruling for 12-2, set only on a ruling that names the harness's diff): a
# stored entry whose harness is exactly that digest, and whose every other field is alike, carries across the change to
# the current harness, said as "carried across the harness change <old> to <new>"; one digest, no wildcard. Unset,
# nothing changes. ctest_carry.py reads its twin, CTEST_HARNESS_ALIKE, for ctest's entries.
import hashlib, json, os, sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import carry  # noqa: E402

VARIABLES = ("ASAN_", "UBSAN_", "LSAN_", "TSAN_", "Malloc", "PYCO_SCRIPT_", "DYLD_")


def harness():
    digest = hashlib.sha256()
    for name in ("presets.sh", "lldb_verdict.sh"):
        digest.update(open(os.path.join(HERE, name), "rb").read())
    return digest.hexdigest()


def entry(build_dir, preset, suite, arguments):
    row = {"key": f"{preset}/{suite}", "path": "", "old": "", "new": "", "also": [], "flagged": False, "suite": suite, "preset": preset, "ctest": None}
    source_root = os.path.realpath(os.path.join(HERE, "..", ".."))
    made = carry.make_entry(row, f"preset@{preset}", "", None, arguments, os.path.realpath(build_dir), source_root, f"pyco-script-{suite}-tests", carry.toolchain())
    made["harness"] = harness()
    made["environment"] = {name: value for name, value in sorted(os.environ.items()) if name.startswith(VARIABLES)}
    return made


def load(store):
    return json.load(open(store)) if os.path.exists(store) else {}


def harness_alike(previous, current, field="harness"):
    # The stored entry with its harness taken as the current one's, when the ruling names the stored harness exactly
    # (PRESETS_HARNESS_ALIKE); else the entry as it is. With it, the reason said.
    ruled = os.environ.get("PRESETS_HARNESS_ALIKE", "")
    if previous is None or not ruled or previous.get(field) != ruled or current.get(field) == ruled:
        return previous, ""
    return dict(previous, **{field: current.get(field)}), f"carried across the harness change {ruled[:12]} to {str(current.get(field))[:12]}; "


def check(store, build_dir, preset, suite, arguments):
    try:
        current = entry(build_dir, preset, suite, arguments)
    except carry.Uncomparable as why:
        return False, f"no entry: {why}"
    previous, across = harness_alike(load(store).get(f"{preset}/{suite}"), current)
    alike, why = carry.decide(previous, current)
    why = across + why if alike else why
    if not alike:
        return False, why
    if previous.get("result") != "passed":
        return False, f"its stored run did not pass ({previous.get('result')})"
    return True, f"CARRIED from {previous.get('table')} ({why}): passed"


def record(store, build_dir, preset, suite, verdict, label, arguments):
    try:
        made = entry(build_dir, preset, suite, arguments)
    except carry.Uncomparable as why:
        print(f"presets_carry: {preset}/{suite} not recorded: {why}")
        return
    entries = load(store)
    made["result"] = "passed" if verdict.startswith("passed") else verdict
    made["table"] = label
    entries[made["key"]] = made
    with open(store + ".new", "w") as out:
        json.dump(entries, out)
    os.replace(store + ".new", store)


def self_test():
    failures = []
    previous = {"key": "dev/core", "harness": "h", "edit": "e", "seed": None, "arguments": ["--case-times"], "environment": {}, "toolchain": "t", "link": "l", "inputs": {}, "objects": {"a.o": "1"}, "result": "passed", "table": "x"}
    current = dict(previous)
    current.pop("result")
    alike, _ = carry.decide(previous, current)
    if not alike:
        failures.append("entries alike in every field must carry")
    current["objects"] = {"a.o": "2"}
    alike, why = carry.decide(previous, current)
    if alike or "objects" not in why:
        failures.append(f"an object that differs must rerun the suite, named: {why}")
    # The harness ruling: the named digest alone carries, and only when every other field is alike, said.
    current = dict(previous, harness="new")
    current.pop("result")
    os.environ["PRESETS_HARNESS_ALIKE"] = "h"
    taken, across = harness_alike(previous, current)
    if not carry.decide(taken, current)[0] or "carried across the harness change h to new" not in across:
        failures.append("an entry differing in the named harness alone must carry, said")
    if carry.decide(*harness_alike(dict(previous, harness="other"), current)[:1], current)[0]:
        failures.append("a harness not the one named must not carry")
    other = dict(current, objects={"a.o": "2"})
    if carry.decide(harness_alike(previous, other)[0], other)[0]:
        failures.append("a harness change with another field differing must not carry")
    os.environ.pop("PRESETS_HARNESS_ALIKE")
    if carry.decide(harness_alike(previous, current)[0], current)[0]:
        failures.append("without the ruling a harness change must not carry")
    for failure in failures:
        print(f"presets_carry self-test: FAILED: {failure}")
    print("presets_carry self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    arguments = sys.argv[1:]
    if arguments == ["--self-test"]:
        sys.exit(self_test())
    if len(arguments) >= 5 and arguments[0] == "check":
        carried, why = check(arguments[1], arguments[2], arguments[3], arguments[4], arguments[5:])
        print(why)
        sys.exit(0 if carried else 1)
    if len(arguments) >= 7 and arguments[0] == "record":
        record(arguments[1], arguments[2], arguments[3], arguments[4], arguments[5], arguments[6], arguments[7:])
        sys.exit(0)
    print("usage: presets_carry.py check <store> <build dir> <preset> <suite> [argument...] | record <store> <build dir> <preset> <suite> <verdict> <label> [argument...] | --self-test")
    sys.exit(2)
