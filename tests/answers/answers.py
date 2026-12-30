#!/usr/bin/env python3
"""tests/answers/answers.py: runs one set of programs whose answers were worked out apart from the compiler.

The suites hold the engines to each other, and a fault that every engine shares passes them all: they share one checker
and one IR builder. A set holds the whole of Pyco Script to docs/language/ instead. It makes small programs that cross
two features of the language, each with the answer its writer worked out from the specification, by hand or by a model
that knows nothing of the compiler.

    python3 -I tests/answers/answers.py tests/answers/<set> --host=<the host> --into=<directory>
        [--lldb=<lldb>] [--seed=<number>] [--only=<text>]
    python3 -I tests/answers/answers.py tests/answers/<set> --write=<directory> [--seed=<number>]
    python3 -I tests/answers/answers.py --self-test --host=<the host> --into=<directory> [--lldb=<lldb>]

- **A set** is a file beside this one. A `.py` file has `COUNT`, how many programs it makes, and `programs()`, which gives
  them (program.py). One whose programs are drawn has `SEEDED = True` and `programs(seed)`: a run draws a seed and prints
  it, and `--seed=` makes those programs again. A `.txt` file holds programs written by hand, each after a line
  `#### <name>=<answer>`, and says how many it holds.
- **An answer** is what the program must end by, at both levels: the number `main` returns, a trap's name, `e<code>` for
  a program refused with errors of that code alone, or `e` for one refused with any error.
- **A run** writes the programs into `--into`, named `<name>=<answer>.pyco`, and the host (host.cpp, built as
  pyco-script-answers-host) compiles and runs each, PART of them in a process, under lldb where there is one. A wrong
  answer is said with the program's path, what was worked out and what came, and its program stays there; the others are
  deleted. A set that made another number of programs than it holds, or two of one name, fails, so a program that is no
  longer made is never a pass.
- **`--write=`** writes the programs alone. **`--only=`** runs those whose names hold a text.
- **`--self-test`** runs programs planted with a wrong answer of every kind, and passes when each of them, and nothing
  else, is found wrong as it was planted.

Exit 0 when every program gave its answer, 1 when one did not, 2 for a wrong command line."""
import importlib
import os
import random
import re
import shutil
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True  # a set is read from the source tree, which a run writes nothing into
from program import program_t  # noqa: E402

# Programs in one process of the host: a crash loses the rest of its part alone.
PART = 150
# A hang's guard for one part: steps.py's, the slowest, took 51 s on the sanitizers.
PART_SECONDS = 300
# lldb sometimes never starts its program. The host's first act is to open the answers' file, so a launch with no such
# file by then is ended and made again, once.
START_SECONDS = 30
# The wrong programs a run names, and the lines of what the compiler said of each.
NAMED_MOST = 30
SAID_MOST = 8


def is_right(answer, came):
    """Whether the host's line `came` is what `answer` asks for."""
    if re.fullmatch(r"-?\d+|e\d{4}", answer):
        return came == answer
    if answer == "e":
        return re.fullmatch(r"e\d{4}( e\d{4})*", came) is not None
    return came == "trap " + answer


def read_answers(path):
    """The answers' file as a list of (answer, what the compiler said), and whether it ended with END."""
    if not os.path.exists(path):
        return [], False
    with open(path, encoding="utf-8", errors="replace") as file:
        lines = file.read().split("\n")
    answers = []
    for line in lines[:-1]:  # what follows the last line's end is empty, or a line cut short
        if line == "END":
            return answers, True
        if line.startswith("  "):
            answers[-1][1].append(line[2:])
        else:
            answers.append((line, []))
    return answers, False


def end_processes(host):
    """Ends what a run left of its own copy of the host, by that copy's path: lldb's server starts the program in a
    process group of its own, which the end of lldb's group doesn't reach."""
    subprocess.run(["pkill", "-9", "-f", "^" + re.escape(host) + "( |$)"], stdin=subprocess.DEVNULL)


def launch(options, host, listed, answers, output):
    """One process of the host over the programs `listed` names; False when it never started."""
    command = [host, listed, answers]
    if options.lldb:
        command = [options.lldb, "--batch", "-o", "process launch -X false", "-k", "bt 6", "-k", "process kill", "-k", "quit", "--"] + command
    with open(output, "wb") as out:
        started = time.monotonic()
        run = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT, start_new_session=options.lldb is not None)
        while run.poll() is None and time.monotonic() - started < PART_SECONDS:
            if time.monotonic() - started > START_SECONDS and not os.path.exists(answers):
                break
            time.sleep(0.05)
        if run.poll() is None:
            if options.lldb:
                os.killpg(run.pid, signal.SIGKILL)
            else:
                run.kill()
            run.wait()
    if options.lldb:
        end_processes(host)
    return os.path.exists(answers)


def run_part(options, host, part, at):
    """The part's answers, a (came, said) for each program, and a line saying why when the host did not end well."""
    listed, answers, output = (os.path.join(options.into, f"{name}-{os.getpid()}-{at}.txt") for name in ("programs", "answers", "output"))
    with open(listed, "w", encoding="utf-8", newline="\n") as file:
        file.write("".join(os.path.join(options.into, program.file()) + "\n" for program in part))
    if not launch(options, host, listed, answers, output) and not launch(options, host, listed, answers, output):
        with open(output, encoding="utf-8", errors="replace") as file:
            return [("not run", [])] * len(part), "the host never started: " + file.read().strip()[-300:]
    came, whole = read_answers(answers)
    why = None
    if not whole or len(came) != len(part):
        with open(output, encoding="utf-8", errors="replace") as file:
            stopped = [line.strip() for line in file if "stop reason" in line or "frame #" in line or "ERROR" in line or "could not be read" in line]
        why = f"the host ended after {len(came)} of its {len(part)} programs: " + (" | ".join(stopped[:7]) or f"no stop seen, its limit is {PART_SECONDS} s")
        if len(came) < len(part):
            came.append(("the host ended while it ran", []))
        came += [("not run", [])] * (len(part) - len(came))
    for path in (listed, answers, output):
        os.remove(path)
    return came, why


def write(folder, programs):
    os.makedirs(folder, exist_ok=True)
    for program in programs:
        with open(os.path.join(folder, program.file()), "w", encoding="utf-8", newline="\n") as file:
            file.write(program.text)


def run(options, programs, told=print, without=None):
    """Runs the programs and tells of each wrong one: the wrong ones, each its name and what came. The self-test leaves
    the program `without` unwritten."""
    write(options.into, [program for program in programs if program.name != without])
    host = os.path.join(options.into, f"host-{os.getpid()}{os.path.splitext(options.host)[1]}")
    shutil.copy2(options.host, host)
    wrong = []
    try:
        for at in range(0, len(programs), PART):
            part = programs[at:at + PART]
            came, why = run_part(options, host, part, at)
            if why is not None:
                told(why)
            for program, (answer, said) in zip(part, came):
                path = os.path.join(options.into, program.file())
                if is_right(program.answer, answer):
                    os.remove(path)
                    continue
                if program.wrong is not None and re.fullmatch(r"-?\d+", answer):
                    answer = f"{answer} ({program.wrong(int(answer))})"
                wrong.append((program.name, answer))
                if len(wrong) <= NAMED_MOST:
                    told(f"{path}: worked out {program.answer}, came {answer}" + "".join("\n    " + line for line in said[:SAID_MOST]))
    finally:
        os.remove(host)
    if len(wrong) > NAMED_MOST:
        told(f"and {len(wrong) - NAMED_MOST} more")
    return wrong


def written_by_hand(path):
    """The programs of a `.txt` set, and how many it says it holds."""
    with open(path, encoding="utf-8") as file:
        head, *parts = file.read().split("\n#### ")
    programs = []
    for part in parts:
        named, text = part.split("\n", 1)
        name, answer = named.rsplit("=", 1)
        programs.append(program_t(name, text if text.endswith("\n") else text + "\n", answer))
    said = re.search(r"holds (\d+) programs", head)
    return programs, int(said[1]) if said else None


def main_that(gives, before=""):
    return f"{before}main :: function() int {{\n    {gives}\n}}\n"


def self_test(options):
    """Programs planted right and wrong, each kind of answer both ways; and a host that stops, and one with an end cut off."""
    seven = main_that("return 7")
    divides = main_that("return 7 / none_of(7)", "none_of :: function(value int) int {\n    return value - 7\n}\n\n")
    refused = main_that('return "7"')
    twice = main_that('text := 7\n    text = "7"\n    return nowhere')
    modules = "import part\n\n" + main_that("return part.SEVEN") + "\n# file: part.pyco\nexport SEVEN :: 7\n"
    planted = [
        ("number", seven, 7, None), ("number_wrong", seven, 8, "7 (eight is no seven)"), ("negative", main_that("return -7"), -7, None),
        ("trap", divides, "division_by_zero", None), ("trap_wrong", divides, "integer_overflow", "trap division_by_zero"),
        ("trap_for_a_number", divides, 7, "trap division_by_zero"), ("number_for_a_trap", seven, "division_by_zero", "7 (eight is no seven)"),
        ("refused", refused, "e0316", None), ("refused_by_any", refused, "e", None), ("refused_by_another", refused, "e0301", "e0316"),
        ("refused_for_a_number", refused, 7, "e0316"), ("refused_by_two", twice, "e0316", "e0316 e0202"), ("not_refused", seven, "e", "7 (eight is no seven)"),
        ("modules", modules, 7, None),
    ]
    programs = [program_t(name, text, answer, lambda number: "eight is no seven") for name, text, answer, _ in planted]
    failures = []
    found = {name: came for name, came in run(options, programs, told=lambda line: None)}
    for name, _, _, came in planted:
        if found.get(name) != came:
            failures.append(f"{name} was found {found.get(name)!r} and planted {came!r}")
    # A list that names a file that isn't there stops the host at it: the first is answered, that one is the one it
    # stopped at, and the last never ran.
    gone = [program_t(name, seven, 7) for name in ("before", "gone", "after")]
    found = {name: came for name, came in run(options, gone, told=lambda line: None, without="gone")}
    if set(found) != {"gone", "after"} or found["after"] != "not run":
        failures.append(f"a host stopped at the second of three programs was read {found}")
    for program in programs + gone:
        if os.path.exists(os.path.join(options.into, program.file())):
            os.remove(os.path.join(options.into, program.file()))
    # What a set holds of its own making, where it says.
    failures += [f"model: {failure}" for failure in importlib.import_module("model").self_test()]
    for failure in failures:
        print("answers self-test: FAILED: " + failure)
    print("answers self-test: " + (f"{len(failures)} failed" if failures else "passed"))
    return 1 if failures else 0


class options_t:
    set = host = into = lldb = seed = only = write = None
    self_test = False


def parsed(arguments):
    options = options_t()
    for argument in arguments:
        name, equals, value = argument.partition("=")
        if argument == "--self-test":
            options.self_test = True
        elif name in ("--host", "--into", "--lldb", "--seed", "--only", "--write") and equals:
            setattr(options, name[2:], value)
        elif not argument.startswith("-") and options.set is None:
            options.set = argument
        else:
            return None
    if options.self_test == (options.set is not None) or options.self_test and options.write is not None:
        return None
    if options.set is not None and not (os.path.isfile(options.set) and options.set.endswith((".py", ".txt"))):
        return None
    if options.write is None and (options.host is None or options.into is None):
        return None
    if options.seed is not None and not options.seed.isdecimal():
        return None
    return options


def main():
    options = parsed(sys.argv[1:])
    if options is None:
        print(__doc__)
        return 2
    if options.self_test:
        return self_test(options)
    began = time.monotonic()
    said, kind = os.path.splitext(os.path.basename(options.set))
    chosen = None
    if kind == ".py":
        sys.path.insert(0, os.path.dirname(os.path.abspath(options.set)))
        chosen = importlib.import_module(said)
    seeded = getattr(chosen, "SEEDED", False)
    if options.seed is not None and not seeded:
        print(f"{said} draws nothing, so it takes no seed")
        return 2
    if seeded:
        seed = int(options.seed) if options.seed is not None else random.SystemRandom().randrange(1, 10 ** 8)
        said += f", seed {seed}"
        programs, count = list(chosen.programs(seed)), chosen.COUNT
    elif chosen is not None:
        programs, count = list(chosen.programs()), chosen.COUNT
    else:
        programs, count = written_by_hand(options.set)
    print(f"{said}: {len(programs)} programs", flush=True)
    names = {program.file() for program in programs}
    if len(programs) != count or len(names) != count:
        print(f"{said}: FAILED: {len(programs)} programs under {len(names)} names were made, and the set holds {count}")
        return 1
    if options.write is not None:
        write(options.write, programs)
        return 0
    if options.only is not None:
        programs = [program for program in programs if options.only in program.name]
    wrong = run(options, programs)
    print(f"{said}: {len(programs)} programs, {len(wrong)} wrong, {time.monotonic() - began:.0f} s")
    return 1 if wrong or not programs else 0


if __name__ == "__main__":
    sys.exit(main())
