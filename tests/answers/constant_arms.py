"""tests/answers/constant_arms.py: a value that a `match` or a ternary chooses, where a constant that doesn't fit is an
error: a divisor, a shift's count, an index and a slice's bound of a fixed array, an operand of a sum, of a negation and
of a conversion. By what the arm it takes and another one hold, by the choice's form, and on a turn that runs and on one
that doesn't. A choice is constant where its value and every arm are (18), and such a constant is refused wherever it
stands (03, 09); any other choice is met as it runs, or never. And what stays a constant all the same (18): a choice in a
constant's own place, whose arm that isn't taken would trap, and one of untyped arms that waits for its type (03)."""
import re
from program import program_t

COUNT = 2181


class place_t:
    """Where the choice stands: `line` writes `@` for it, on `x` 40 and `cells` of [0, 0, 0, 7]. An arm that is right
    there and one that isn't, the error and the trap of that one, and what `x + cells[3]` is once the line has run
    with the first."""

    def __init__(self, name, line, right, wrong, error, trap, given):
        self.name, self.line, self.right, self.wrong, self.error, self.trap, self.given = name, line, right, wrong, error, trap, given


PLACES = [
    place_t("a divisor", "x = x / (@)", "3", "0", "e0306", "division_by_zero", 13 + 7),
    place_t("a compound divisor", "x /= @", "3", "0", "e0306", "division_by_zero", 13 + 7),
    place_t("a remainder's divisor", "x = x % (@)", "3", "0", "e0306", "division_by_zero", 1 + 7),
    place_t("a left shift's count", "x = x << (@)", "1", "99", "e0307", "shift_out_of_range", 80 + 7),
    place_t("a compound shift's count", "x >>= @", "1", "99", "e0307", "shift_out_of_range", 20 + 7),
    place_t("an index read", "x += cells[@]", "3", "9", "e0901", "index_out_of_bounds", 47 + 7),
    place_t("an index written", "cells[@] = 5", "3", "9", "e0901", "index_out_of_bounds", 40 + 5),
    place_t("a slice's bound", "x += cells[0 ..< (@)].length()", "3", "9", "e0901", "index_out_of_bounds", 43 + 7),
    place_t("a sum's operand", "x += int(int8(100) + (@))", "int8(3)", "int8(100)", "e0308", "integer_overflow", 143 + 7),
    place_t("a negation's operand", "x += int(-(@))", "int8(3)", "int8(-128)", "e0308", "integer_overflow", 37 + 7),
    place_t("a conversion of a number", "x += int(int8(@))", "3", "300", "e0304", "conversion_out_of_range", 43 + 7),
    place_t("a conversion of a float", "x += int(@)", "3.0", "3.0e20", "e0304", "conversion_out_of_range", 43 + 7),
]


def lines(text):
    """`text` with a match's arms, written `{ 47 => a | _ => b }` here, on lines of their own."""
    if "=>" not in text:
        return text
    return re.sub(r"(match [^{]+\{) ", r"\1\n    ", text).replace(" | ", "\n    ").replace(" }", "\n}")


# Each choice: its text, each taking `$` and not `#`, and whether its value is constant.
CHOICES = [
    ("a match's last arm", "match 1 { 47 => # | _ => $ }", True),
    ("a match's first arm", "match 47 { 47 => $ | _ => # }", True),
    ("a match of a bool", "match true { false => # | true => $ }", True),
    ("a match of a text", 'match "b" { "a" => # | _ => $ }', True),
    ("a match in a match's arm", "match 1 { 47 => # | _ => match 2 { 5 => # | _ => $ } }", True),
    ("a ternary's first arm", "if 1 < 2 then $ else #", True),
    ("a ternary's last arm", "if 2 < 1 then # else $", True),
    ("a match of a variable", "match one { 47 => # | _ => $ }", False),
]
# What an arm holds: its text, whether it is constant, and whether it is right in its place.
ARMS = [("a number", True, True), ("a wrong number", True, False), ("a variable", False, True), ("a wrong variable", False, False), ("a call", False, True)]

# A constant's own place, or one that gives the arms their type: what stands before `main`, what `main` returns, the answer.
KEPT = [
    ("an arm not taken that calls what would trap", "fails :: function() int { return [1, 2][5] }\nK :: match 1 { 1 => 5 | _ => fails() }\n", "K", 5),
    ("the same of a ternary", "fails :: function() int { return [1, 2][5] }\nK :: if 1 == 1 then 5 else fails()\n", "K", 5),
    ("an arm not taken that calls a method", 'K :: match "a" { "a" => 5 | _ => "abc".length() }\n', "K", 5),
    ("an arm taken that calls", 'K :: match "b" { "a" => 5 | _ => "abc".length() }\n', "K", 3),
    ("a call's value matched", "pick :: function(n int) int { return n + 1 }\nK :: match pick(1) { 2 => 6 | _ => 1 }\n", "K", 6),
    ("an arm's binding", "kind :: enum { held(n int), none_of }\nK :: match kind.held(8) { .held(n) => n | .none_of => 1 }\n", "K", 8),
    ("an arm not taken with a binding", "kind :: enum { held(n int), none_of }\nK :: match kind.none_of { .held(n) => n | .none_of => 9 }\n", "K", 9),
    ("a divisor of zero in a constant", "K :: 5 / (match 1 { 47 => 3 | _ => 0 })\n", "K", "e0306"),
    ("a zero not taken in a constant", "K :: 6 / (match 1 { 47 => 0 | _ => 3 })\n", "K", 2),
    ("a variable's arm in a constant", "main_is :: function(y int) int {\n    K :: match 1 { 47 => y | _ => 3 }\n    return K\n}\n", "main_is(1)", "e0209"),
    ("a fixed array's length", "", "[match 3 { 3 => 4 | _ => 9 }]int{}.length()", 4),
    ("an enum case's value", "level :: enum { low = match 1 { 1 => 4 | _ => 7 }, high = 9 }\n", "int(level.low)", 4),
    ("a field's default", "box :: struct { n int = match 1 { 1 => 4 | _ => 7 } }\n", "box{}.n", 4),
    ("arms that wait for a float", "tenths :: function(v float) int { return int(v * 5.0) }\n", "tenths(match 1 { 47 => 3 | _ => 7 })", 35),
    ("arms that wait beside a choice of a variable", "tenths :: function(v float, c bool) int { return int(v * 5.0) }\ngiven :: function(c bool) int { return tenths(match 1 { 47 => (if c then 1 else 2) | _ => 7 }, c) }\n", "given(true)", 35),
    ("arms that wait for a byte", "wide :: function(v uint8) int { return int(v) }\n", "wide(match 1 { 47 => 3 | _ => 255 })", 255),
    ("an arm taken that misfits its type", "wide :: function(v uint8) int { return int(v) }\n", "wide(match 1 { 47 => 3 | _ => 300 })", "e0304"),
    ("an arm not taken that would misfit its type", "wide :: function(v uint8) int { return int(v) }\n", "wide(match 1 { 47 => 300 | _ => 3 })", 3),
    ("an `is` of a constant in a divisor", "", "6 / (if 1 is 1 then 3 else 0)", 2),
    ("a match of a constant in a condition", "", "if (match 1 { 47 => false | _ => true }) then 4 else 5", 4),
    ("the same beside a variable's arm", "given :: function(c bool) int { return if (match 1 { 47 => c | _ => true }) then 4 else 5 }\n", "given(false)", 4),
]


def programs():
    made = []
    for which, place in enumerate(PLACES):
        for number, (choice, text, known) in enumerate(CHOICES):
            # Half the choices at a place, the other half at the next, and the first of all at each.
            if number != 0 and (which + number) % 2 == 0:
                continue
            for taken, constant, right in ARMS[:4]:
                for other, other_constant, other_right in ARMS:
                    texts = {"a number": place.right, "a wrong number": place.wrong, "a variable": "fine", "a wrong variable": "wrong", "a call": "given(fine)"}
                    line = place.line.replace("@", text.replace("#", texts[other]).replace("$", texts[taken]))
                    line = lines(line)
                    for runs in (True, False):
                        if known and constant and other_constant and not right:
                            answer = place.error
                        elif not known and constant and other_constant and place.error == "e0304" and not (right and other_right):
                            # Two untyped constants of no single value wait, and a conversion reaches each arm (03).
                            answer = place.error
                        else:
                            answer = 47 if not runs else place.given if right else place.trap
                        body = (f"given :: function[T](value T) T {{ return value }}\n\nmain :: function() int {{\n    x := 40\n    cells := [4]int{{}}\n    cells[3] = 7\n    one := 1\n"
                                f"    fine := {place.right}\n    wrong := {place.wrong}\n    seen := given(fine) == fine && one == 1 && wrong != fine\n"
                                f"    for _ in 0 ..< {1 if runs else 0} {{\n        {line}\n    }}\n    return if seen then x + cells[3] else 0\n}}\n")
                        made.append(program_t(f"{place.name}, {choice}: {taken} beside {other}, {'run' if runs else 'never run'}", body, answer))
    for name, before, returned, answer in KEPT:
        made.append(program_t(f"kept: {name}", lines(before) + f"\nmain :: function() int {{\n    return {lines(returned)}\n}}\n", answer))
    return made
