#!/usr/bin/env python3
# tools/verification/handler_rows.py: the rows each benchmark kernel's inner loops run, held against the handler check's
# table (AQ303), so a kernel added or changed cannot leave a hot handler unheld.
# - **The rows:** tools/kernel_listing.cpp lists each kernel file's optimized bytecode as the benchmark runner compiles
#   it. In each function, the instructions' graph (each falls through unless it is a jump, a return, a jump table or a
#   trap; a branch also goes to its target), their dominators, and the natural loop of each back edge (an edge to an
#   instruction that dominates it). The innermost loops, those holding no other loop's header, give the rows; a
#   function with no loop (a recursive kernel's, a callee's) gives every row it has.
# - **The rule:** every row a kernel's loops run is in the table (handler_table.txt), held or left out with its reason,
#   and each table row's kernels are exactly the files whose loops run it (`-` for a row the table names for another
#   reason). `compiled/`, whose programs are compiled and never run, is no kernel's. A row past either way fails, naming the row and its kernels, so the table is brought up to date in the
#   cut that changes a kernel.
# The listing runs under lldb (CLAUDE.md), with a time limit and stdin from /dev/null.
# Usage: python3 -I handler_rows.py --lldb=<lldb> <pyco-script-kernel-listing> <benchmarks directory> <handler_table.txt>;
# --print <same> prints each row's kernels as the table's field; --self-test.
import glob
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import handler_check  # noqa: E402

# The compile entry's programs, compiled and never run: their loops run on the charging VM alone, whose handlers
# charge_measure.py holds.
COMPILED_ALONE = {"compiled"}
NO_FALL_THROUGH = {"jump", "return_values", "return_value", "return_none", "jump_table", "trap"}


def listing(lldb, program, files):
    """The listing's text, or None with a line saying why."""
    command = [lldb, "--batch", "-o", "process launch -X false", "-k", "bt 6", "-k", "process kill", "-k", "quit", "--", program] + files
    try:
        result = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, text=True, errors="replace", timeout=300, start_new_session=True)
    except subprocess.TimeoutExpired:
        print("handler_rows: the listing passed its 300 s limit")
        return None
    if not re.search(r"exited with status = 0 ", result.stdout):
        print("handler_rows: the listing did not end with status 0: " + " | ".join(result.stdout.strip().split("\n")[-4:]))
        return None
    return result.stdout


def function_rows(instructions):
    """The rows of one function's innermost loops, or all of its rows when it has none. `instructions` is its
    (offset, row, operands) in order."""
    count = len(instructions)
    if count == 0:
        return set()
    at = {offset: index for index, (offset, _row, _rest) in enumerate(instructions)}
    successors = []
    for index, (_offset, row, rest) in enumerate(instructions):
        following = [at[int(target)] for target in re.findall(r"-> (\d+)", rest) if int(target) in at]
        if row not in NO_FALL_THROUGH and index + 1 < count:
            following.append(index + 1)
        successors.append(following)
    predecessors = [[] for _ in range(count)]
    for index, following in enumerate(successors):
        for other in following:
            predecessors[other].append(index)
    dominators = [set(range(count)) for _ in range(count)]
    dominators[0] = {0}
    changed = True
    while changed:
        changed = False
        for index in range(1, count):
            sets = [dominators[other] for other in predecessors[index]]
            found = (set.intersection(*sets) if sets else set()) | {index}
            if found != dominators[index]:
                dominators[index], changed = found, True
    loops = []
    for source in range(count):
        for header in successors[source]:
            if header in dominators[source]:
                body, work = {header, source}, [source]
                while work:
                    for other in predecessors[work.pop()]:
                        if other not in body:
                            body.add(other)
                            work.append(other)
                loops.append((header, body))
    headers = {header for header, _body in loops}
    inner = [body for header, body in loops if not (headers - {header}) & body] if loops else [set(range(count))]
    return {instructions[index][1] for body in inner for index in body}


def kernel_rows(text):
    """Each row's kernels: {row: set of kernel files' names} from the listing's text."""
    found = {}
    for block in text.split("==== ")[1:]:
        name = block.split("\n", 1)[0].strip()
        for function in re.split(r"^function \d+ ", block, flags=re.M)[1:]:
            matches = (re.match(r"\s+(\d+)\s+(\w+)(.*)", line) for line in function.split("\n"))
            instructions = [(int(m.group(1)), m.group(2), m.group(3)) for m in matches if m]
            for row in function_rows(instructions):
                found.setdefault(row, set()).add(name)
    return found


def compare(found, table, left_out):
    """The problems: a loop row the table does not name, or a table row whose kernels are not its loops'."""
    named = {name: kernels for name, _most, kernels in table}
    named.update({name: kernels for name, kernels in left_out})
    problems = []
    for row, kernels in sorted(found.items()):
        if row not in named:
            problems.append(f"{row}: run by the loops of {','.join(sorted(kernels))}, and not in the table")
        elif named[row] != kernels:
            problems.append(f"{row}: the table gives kernels {','.join(sorted(named[row])) or '-'}, its loops' are {','.join(sorted(kernels))}")
    for row, kernels in sorted(named.items()):
        if kernels and row not in found:
            problems.append(f"{row}: the table gives kernels {','.join(sorted(kernels))}, and no kernel's loop runs it")
    return problems


def self_test():
    """The loops and the rule on listings given: a rotated loop (fib_iterative's) found, a backward jump to a shared
    return no loop, a function without one taken whole; a table naming every row passes, and one missing a row, one
    with a row's kernels wrong, and one naming a kernel no loop has each fail alone."""
    text = """==== rotated
function 0 f (int32) -> (uint64), frame 6
     0  branch_less_equal_signed_short r0, 0 -> 16
     2  load_immediate r1, int32 0
    10  step
    11  wrapping_add_uint64 r2, r2, r3
    13  branch_less_signed r1, r0 -> 20
    15  return_values r3, 1
    16  load_immediate r3, uint64 0
    18  jump -> 15
    20  move r5, r3
    23  jump -> 10
==== whole
function 0 g (int32) -> (int32), frame 3
     0  branch_greater_equal_signed_short r0, 2 -> 6
     2  call r1, 0
     4  return_values r1, 1
     6  return_values r0, 1
"""
    found = kernel_rows(text)
    wanted = {"step": {"rotated"}, "wrapping_add_uint64": {"rotated"}, "branch_less_signed": {"rotated"}, "move": {"rotated"},
              "jump": {"rotated"}, "branch_greater_equal_signed_short": {"whole"}, "call": {"whole"}, "return_values": {"whole"}}
    held = found == wanted
    if not held:
        print(f"handler_rows: self-test: the rows found: {found}")
    zero = {"bl": 0, "stack": 0, "adrp": 0}
    table = [(row, zero, kernels) for row, kernels in wanted.items() if row != "call"] + [("branch_true", zero, set())]
    left = [("call", {"whole"})]
    shapes = {"a row missing": ([entry for entry in table if entry[0] != "move"], left),
              "a row's kernels wrong": ([entry if entry[0] != "jump" else ("jump", zero, {"whole"}) for entry in table], left),
              "a kernel no loop has": (table + [("bit_and", zero, {"rotated"})], left)}
    if compare(found, table, left):
        print(f"handler_rows: self-test: the whole table refused: {compare(found, table, left)}")
        held = False
    for name, (shape, shape_left) in shapes.items():
        if len(compare(found, shape, shape_left)) != 1:
            print(f"handler_rows: self-test: {name}: {len(compare(found, shape, shape_left))} problems, not 1")
            held = False
    print(f"handler_rows: self-test {'passed' if held else 'FAILED'}: the loops, the whole table and 3 refused")
    return held


def main(arguments):
    if "--self-test" in arguments:
        return 0 if self_test() else 1
    lldbs = [argument[len("--lldb="):] for argument in arguments if argument.startswith("--lldb=")]
    printing = "--print" in arguments
    arguments = [argument for argument in arguments if not argument.startswith(("--lldb=", "--print"))]
    program, directory, table_path = arguments
    files = sorted(path for path in glob.glob(os.path.join(directory, "*", "*.pyco")) if os.path.basename(os.path.dirname(path)) not in COMPILED_ALONE)
    text = listing(lldbs[0] if lldbs else "lldb", program, files) if files else None
    if text is None:
        print("handler_rows: no listing, so nothing was checked: FAILED")
        return 1
    found = kernel_rows(text)
    if printing:
        for row, kernels in sorted(found.items()):
            print(f"{row} {','.join(sorted(kernels))}")
        return 0
    table, left_out = handler_check.read_table(table_path, with_kernels=True)
    problems = compare(found, table, left_out)
    for problem in problems:
        print(f"handler_rows: {problem}")
    print(f"handler_rows: {len(files)} kernel files, {len(found)} rows their inner loops run, against the table's "
          f"{len(table)} held and {len(left_out)} left out: {'held' if not problems else 'NOT HELD'}")
    return 0 if not problems and self_test() else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
