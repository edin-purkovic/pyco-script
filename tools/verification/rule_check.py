#!/usr/bin/env python3
# tools/verification/rule_check.py: every rule of the bytecode verifier held (plans/005-data 11 R5). A rule of
# pyco-script/src/bytecode/rules.inc is held when an aimed kind of the bytecode fuzz expects it (its name in
# tests/spec/bytecode_fuzz.cpp, as `rule_t::<name>`) or a case of the bytecode suite names it (in tests/bytecode/*.cpp).
# The table is read from those sources at every run, so a rule added without a kind or a case fails it at once, and
# none is held by a list kept beside them. Rules a blind mutant breaks alone are held by their cases; the coverage
# run prints the rules no mutant broke, and asserts nothing of them.
#
# Usage: python3 -I tools/verification/rule_check.py <repository>   (exits 1 on a rule held by neither)
#        python3 -I tools/verification/rule_check.py --self-test      (planted sources: one rule unheld, refused;
#                                                                     each held one way alone, passed)
import glob, os, re, shutil, sys, tempfile

RULE = re.compile(r"^PYCO_SCRIPT_RULE\((\w+),", re.M)
NAMED = re.compile(r"\brule_t::(\w+)")


def rules_of(text):
    return RULE.findall(text)


def named_in(paths):
    named = set()
    for path in paths:
        named.update(NAMED.findall(open(path, encoding="utf-8").read()))
    return named


def check(root):
    rules = rules_of(open(os.path.join(root, "pyco-script/src/bytecode/rules.inc"), encoding="utf-8").read())
    aimed = named_in([os.path.join(root, "tests/spec/bytecode_fuzz.cpp")])
    cases = named_in(sorted(glob.glob(os.path.join(root, "tests/bytecode/*.cpp"))))
    unheld = [rule for rule in rules if rule not in aimed and rule not in cases]
    print(f"rule_check: {len(rules)} rules; {sum(1 for rule in rules if rule in aimed)} expected by an aimed kind of the bytecode fuzz, "
          f"{sum(1 for rule in rules if rule in cases)} named by a case of the bytecode suite, "
          f"{sum(1 for rule in rules if rule in cases and rule not in aimed)} by a case alone")
    for rule in unheld:
        print(f"rule_check: FAILED: {rule} is expected by no aimed kind and named by no case")
    if not rules:
        print("rule_check: FAILED: no rule read from rules.inc")
    return 0 if rules and not unheld else 1


def self_test():
    failures = []
    planted = []

    def plant(rules, aimed, cases):
        root = tempfile.mkdtemp(prefix="rule_check_")
        planted.append(root)
        for directory in ("pyco-script/src/bytecode", "tests/spec", "tests/bytecode"):
            os.makedirs(os.path.join(root, directory))
        open(os.path.join(root, "pyco-script/src/bytecode/rules.inc"), "w").write(
            "// PYCO_SCRIPT_RULE(name, \"description\"): the comment line names no rule\n" + "".join(f"PYCO_SCRIPT_RULE({rule}, \"x\")\n" for rule in rules))
        open(os.path.join(root, "tests/spec/bytecode_fuzz.cpp"), "w").write("".join(f"change->expected = bytecode::rule_t::{rule};\n" for rule in aimed))
        open(os.path.join(root, "tests/bytecode/verifier_tests.cpp"), "w").write("".join(f"{{bytecode::rule_t::{rule}}},\n" for rule in cases))
        return root

    devnull = open(os.devnull, "w")
    held = sys.stdout
    sys.stdout = devnull
    try:
        if check(plant(["magic", "version", "flags"], ["magic"], ["version", "flags"])) != 0:
            failures.append("every rule held, by a kind or a case, was refused")
        if check(plant(["magic", "version", "flags"], ["magic"], ["version"])) == 0:
            failures.append("flags, held by neither, was passed")
        if check(plant(["magic"], [], ["magic"])) != 0:
            failures.append("a rule held by a case alone was refused")
        if check(plant(["magic"], ["magic"], [])) != 0:
            failures.append("a rule held by an aimed kind alone was refused")
        if check(plant([], [], [])) == 0:
            failures.append("an empty rules.inc was passed")
    finally:
        sys.stdout = held
        for root in planted:
            shutil.rmtree(root, ignore_errors=True)
    for failure in failures:
        print(f"rule_check self-test: FAILED: {failure}")
    print("rule_check self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    if len(sys.argv) != 2:
        print("usage: rule_check.py <repository> | --self-test")
        sys.exit(2)
    sys.exit(check(sys.argv[1]))
