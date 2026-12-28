"""tests/answers/program.py: what a set of programs with worked-out answers gives the runner (answers.py)."""
import re


class program_t:
    """One program: its name in the set, its text, its answer, and what a wrong number says (`wrong(number)`), for a set
    whose `main` tells which of its cases failed.

    An answer is the number `main` returns, a trap's name, `e<code>` for a program refused with errors of that code
    alone, or `e` for one refused with any error. The program's file holds it: `<name>=<answer>.pyco`."""

    def __init__(self, name, text, answer, wrong=None):
        self.name = name
        self.text = text
        self.answer = str(answer)
        self.wrong = wrong

    def file(self):
        return re.sub(r"[^A-Za-z0-9_.-]+", "_", self.name) + "=" + self.answer + ".pyco"


def called_for_a_constant(program):
    """`program` with its `main` called for a constant, so the compiler runs it, and a `main` that gives the constant."""
    head = "main :: function() int {\n"
    assert program.text.count(head) == 1, program.name
    text = program.text.replace(head, "checked :: function() int {\n")
    text += "\nHELD :: checked()\n\nmain :: function() int {\n    return HELD\n}\n"
    return program_t("constant-" + program.name, text, program.answer)
