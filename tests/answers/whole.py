"""tests/answers/whole.py: 09's `sum`, `min`, `max` and `fill` over a whole array, crossed: each type that has them by
each place an array, a fixed array or a span of it can stand in, with drawn elements, none and one among them. A model
written here from 03, 09 and 15 gives what each call must: the sum from a zero, each element in its order, trapping where
a total passes its type; the least and the greatest, a vector's by component, `none` for no elements; and every element
after a fill, those beside a span's part and a copy that shared the array's storage before it. A fill alone is crossed
with the types that have no sum. A program returns 0, or a bit for each step that is wrong; every third also as a
constant (18), whose trap refuses the program (E1802).

Written by the compiler's author from the specification."""
import random
import struct
from program import called_for_a_constant, program_t

SEEDED = True
R = random.Random()
INTEGERS = {"int8": (8, 1), "int16": (16, 1), "int": (32, 1), "int64": (64, 1), "uint8": (8, 0), "uint16": (16, 0), "uint32": (32, 0), "uint64": (64, 0)}


class trapped_t(Exception):
    pass


def narrow(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


class kind_t:
    head = ""
    has_sum = has_bound = True

    def label(self):
        """The type's name in a program's: `?` and brackets are letters there."""
        return self.name.replace("?", "optional_").replace("[]", "array_").replace("[string: ", "map_").replace("[2]", "two_").replace("]", "")


class integer_t(kind_t):
    def __init__(self, name):
        bits, signed = INTEGERS[name]
        self.name = name
        self.low, self.high = (-(1 << (bits - 1)), (1 << (bits - 1)) - 1) if signed else (0, (1 << bits) - 1)
        self.zero = 0

    def text(self, value):
        return str(value) if self.name == "int" else f"{self.name}({value})"

    def draw(self):
        return R.choice((R.randint(self.low, self.high), self.low, self.high, R.randint(max(self.low, -9), 9), R.randint(max(self.low, -9), 9), R.randint(max(self.low, -9), 9)))

    def add(self, first, second):
        if not self.low <= first + second <= self.high:
            raise trapped_t()
        return first + second

    def bound(self, first, second, greatest):
        return max(first, second) if greatest else min(first, second)


class float_t(kind_t):
    """Numbers whose sums depend on their order: quarters beside some that a quarter is lost on."""

    def __init__(self, name, is_narrow):
        self.name, self.rounded = name, narrow if is_narrow else float
        self.large = 16777216.0 if is_narrow else 9007199254740992.0
        self.zero = 0.0

    def text(self, value):
        return repr(value) if self.name == "float" else f"{self.name}({value!r})"

    def draw(self):
        return R.choice((R.randint(-99, 99) / 4, R.randint(-99, 99) / 4, self.large, -self.large, 0.0))

    def add(self, first, second):
        return self.rounded(first + second)

    def bound(self, first, second, greatest):
        return max(first, second) if greatest else min(first, second)


class lanes_t(kind_t):
    def __init__(self, name, lane, count, has_bound=True):
        self.name, self.lane, self.count, self.has_bound = name, lane, count, has_bound
        self.zero = (lane.zero,) * count

    def text(self, value):
        lanes = [self.lane.text(lane) for lane in value]
        if self.name.startswith("mat"):  # its columns
            side = 3 if self.count == 9 else 4
            lanes = [f"vec{side}({', '.join(lanes[at:at + side])})" for at in range(0, self.count, side)]
        return f"{self.name}({', '.join(lanes)})"

    def draw(self):
        return tuple(self.lane.draw() for _ in range(self.count))

    def add(self, first, second):
        return tuple(self.lane.add(one, other) for one, other in zip(first, second))

    def bound(self, first, second, greatest):
        return tuple(self.lane.bound(one, other, greatest) for one, other in zip(first, second))


class distinct_t(kind_t):
    def __init__(self, name, of):
        self.name, self.of, self.zero = name, of, of.zero
        self.head = f"{name} :: distinct {of.name}\n\n"
        self.has_bound = of.has_bound
        self.draw, self.add, self.bound = of.draw, of.add, of.bound

    def text(self, value):
        return f"{self.name}({self.of.text(value)})"


class held_t(kind_t):
    """A type that a fill alone takes: `draw` gives a number, and `form` its value's text."""

    has_sum = has_bound = False

    def __init__(self, name, form, head=""):
        self.name, self.form, self.head = name, form, head

    def text(self, value):
        return self.form(value)

    def draw(self):
        return R.randint(0, 9)


INT = integer_t("int")
FLOAT = float_t("float", True)
SPOT = "spot :: struct { x int, y float }\n\n"
BAG = "bag :: struct { name string, rows []int, at [2]int }\n\n"
KIND = "kind :: enum { round, square(side int), named(name string) }\n\n"
NUMBERS = [integer_t(name) for name in INTEGERS] + [FLOAT, float_t("float64", False)]
SUMMED = list(NUMBERS)
SUMMED += [lanes_t("vec2", FLOAT, 2), lanes_t("vec3", FLOAT, 3), lanes_t("vec4", FLOAT, 4), lanes_t("ivec2", INT, 2), lanes_t("ivec3", INT, 3), lanes_t("ivec4", INT, 4)]
SUMMED += [lanes_t("quat", FLOAT, 4, False), lanes_t("mat3", FLOAT, 9, False), lanes_t("mat4", FLOAT, 16, False)]
SUMMED += [distinct_t("steps", integer_t("int16")), distinct_t("meters", FLOAT), distinct_t("place", lanes_t("vec3", FLOAT, 3)), distinct_t("cell", lanes_t("ivec2", INT, 2)), distinct_t("turn", lanes_t("quat", FLOAT, 4, False))]
FILLED = [
    held_t("bool", lambda n: ("false", "true")[n % 2]),
    held_t("string", lambda n: '"' + "ab" * n + '"'),
    held_t("spot", lambda n: f"spot {{ .x = {n}, .y = {n}.5 }}", SPOT),
    held_t("bag", lambda n: f'bag {{ .name = "n{n}", .rows = [{n}, 1], .at = [{n}, 2] }}', BAG),
    held_t("kind", lambda n: ("kind.round", f"kind.square({n})", f'kind.named("s{n}")')[n % 3], KIND),
    held_t("?int", lambda n: "none" if n % 3 == 0 else str(n)),
    held_t("?bag", lambda n: "none" if n % 3 == 0 else f'bag {{ .name = "m{n}", .rows = [{n}], .at = [2, {n}] }}', BAG),
    held_t("[]int", lambda n: f"[{', '.join(['7'] + [str(n)] * (n % 3))}]"),
    held_t("[2]string", lambda n: f'["{n}", "b"]'),
    held_t("[string: int]", lambda n: f'["a": {n}]'),
    held_t("label", lambda n: f'label("t{n}")', "label :: distinct string\n\n"),
]


class place_t:
    """Where a collection stands. `at` is the text that names it where the four are called: in `main`, or in what `work`
    says. `made()` gives the whole it is, or is a part of, with `edges` elements before it and after it; `before` is
    what `main` does first. `back` reads the whole in `main` afterwards, and `kept` a value that shared its storage or
    stood beside it, which no fill may change."""

    def __init__(self, name, at="a", before="a := made()", head="", work=None, back="a", kept=None, edges=(0, 0), fixed=False, writes=True):
        self.name, self.at, self.before, self.head, self.work, self.back, self.kept = name, at, before, head, work, back, kept
        self.edges, self.fixed, self.writes = edges, fixed, writes


SHARED = "a := made()\nkept := a"
BOX = "box :: struct { n int, cells COLLECTION, m int }\n\n"
BOXED = "b := box { .cells = made() }"
ROWS = "one := 1\nrows := [made(), made()]"
CASED = """cased :: enum { empty, many(cells COLLECTION, k int) }

taken :: function(c cased) COLLECTION {
    return match c {
        .many(cells, _) => cells
        .empty => made()
    }
}

"""
# `work`: a function's parameter and what `main` gives it; or the lines `main` has about the calls, with their depth.
PLACES = [
    place_t("local"),
    place_t("shared", before=SHARED, kept="kept"),
    place_t("fixed", fixed=True),
    place_t("fixed_copied", before=SHARED, kept="kept", fixed=True),
    place_t("given", work=("values COLLECTION", "a"), at="values", writes=False),
    place_t("given_fixed", work=("values COLLECTION", "a"), at="values", writes=False, fixed=True),
    place_t("read", work=("&values COLLECTION", "a"), at="values", writes=False),
    place_t("written", work=("&mutable values COLLECTION", "&mutable a"), at="values", before=SHARED, kept="kept"),
    place_t("written_fixed", work=("&mutable values COLLECTION", "&mutable a"), at="values", fixed=True),
    place_t("span", work=("&mutable values span[TYPE]", "&mutable a"), at="values", before=SHARED, kept="kept"),
    place_t("span_fixed", work=("&mutable values span[TYPE]", "&mutable a"), at="values", fixed=True),
    place_t("span_read", work=("&values span[TYPE]", "a"), at="values", writes=False),
    place_t("part", work=("&mutable values span[TYPE]", "&mutable a[1 ..< COUNT + 1]"), at="values", before=SHARED, kept="kept", edges=(1, 2)),
    place_t("part_fixed", work=("&mutable values span[TYPE]", "&mutable a[2 ..< COUNT + 2]"), at="values", edges=(2, 1), fixed=True),
    place_t("part_read", work=("&values span[TYPE]", "a[1 ..< COUNT + 1]"), at="values", edges=(1, 1), writes=False),
    place_t("sliced", at="a[1 ..< COUNT + 1]", edges=(1, 1), writes=False),
    place_t("result", at="made()", writes=False),
    place_t("constant", at="WHOLE", writes=False, head="WHOLE :: made()\n\n"),
    place_t("constant_fixed", at="WHOLE", writes=False, head="WHOLE :: made()\n\n", fixed=True),
    place_t("field", at="b.cells", before=BOXED + "\nkept := b", back="b.cells", head=BOX, kept="kept.cells"),
    place_t("field_fixed", at="b.cells", before=BOXED, back="b.cells", head=BOX, fixed=True),
    place_t("row", at="rows[one]", before=ROWS + "\nkept := rows", back="rows[1]", kept="kept[1]"),
    place_t("row_beside", at="rows[one]", before=ROWS, back="rows[1]", kept="rows[0]"),
    place_t("row_fixed", at="rows[one]", before=ROWS, back="rows[1]", kept="rows[0]", fixed=True),
    place_t("row_field", at="rows[one].cells", before="one := 1\nrows := [box { .cells = made() }, box { .cells = made() }]", back="rows[1].cells", kept="rows[0].cells", head=BOX),
    place_t("row_field_fixed", at="rows[one].cells", before="one := 1\nrows := [box { .cells = made() }, box { .cells = made() }]", back="rows[1].cells", kept="rows[0].cells", head=BOX, fixed=True),
    place_t("method", work=("this", "b"), at="this.cells", before=BOXED, back="b.cells", head=BOX),
    place_t("captured", work=("wrong |= given(function() int {", "})"), writes=False, head="given :: function(work function() int) int {\n    return work()\n}\n\n"),
    place_t("map_value", work=('if &mutable held := m["k"] {', "}"), at="held", before='m := ["k": made()]\nkept := m', back='(m["k"] ?? made())', kept='(kept["k"] ?? made())'),
    place_t("loop", work=("for &mutable row in rows {", "}"), at="row", before="rows := [made()]\nkept := rows", back="rows[0]", kept="kept[0]"),
    place_t("payload", work=("match c {\n    .empty => { wrong |= 1 }\n    .many(cells, _) => {", "    }\n}"), at="cells", before="c := cased.many(made(), 3)", back="taken(c)", head=CASED, writes=False),
    place_t("maybe", work=("if held := maybe() {", "}"), at="held", head="maybe :: function() ?COLLECTION {\n    return made()\n}\n\n", writes=False),
]


def summed(kind, values):
    total = kind.zero
    for value in values:
        total = kind.add(total, value)
    return total


def bounded(kind, values, greatest, other):
    """The least or the greatest, or `other` where there is none."""
    found = values[0] if values else other
    for value in values[1:]:
        found = kind.bound(found, value, greatest)
    return found


class steps_t:
    """What a program checks, each step its own bit."""

    def __init__(self):
        self.count = 0

    def unless(self, text, value):
        self.count += 1
        value = f"({value})" if "{" in value else value  # a struct's literal in a header (06)
        return f"if {text} != {value} {{ wrong |= {1 << min(self.count - 1, 30)} }}"


def calls(kind, at, values, other, steps, writes):
    """The four as they are called on `at`, whose elements are `values`; and what a fill leaves in each, or None."""
    lines = []
    if kind.has_sum:
        try:
            lines.append(steps.unless(f"{at}.sum()", kind.text(summed(kind, values))))
        except trapped_t:
            return [steps.unless(f"{at}.sum()", kind.text(other))], None
    if kind.has_bound:
        lines += [steps.unless(f"({at}.{name}() ?? {kind.text(other)})", kind.text(bounded(kind, values, name == "max", other))) for name in ("min", "max")]
    if not writes:
        return lines, None
    value = kind.draw()
    given, chosen = kind.text(value), R.randrange(3)
    if chosen == 0 and values:  # an element of its own
        which = R.randrange(len(values))
        value, given = values[which], f"{at}[{which}]"
    elif chosen == 1 and kind.has_bound:  # what it gives itself
        value, given = bounded(kind, values, True, other), f"{at}.max() ?? {kind.text(other)}"
    lines.append(f"{at}.fill({given})")
    if kind.has_bound:
        lines.append(steps.unless(f"({at}.min() ?? {kind.text(other)})", kind.text(value if values else other)))
    return lines, value


def indented(text, by):
    return "".join("    " * by + line + "\n" for line in text.split("\n") if line)


def made_of(kind, collection, values):
    given = f"[{', '.join(kind.text(value) for value in values)}]" if values else f"{collection}{{}}"
    return f"made :: function() {collection} {{\n    return {given}\n}}\n\n"


def drawn(kind, count):
    return [kind.draw() for _ in range(count)]


def answer_of(kind, values):
    try:
        if kind.has_sum:
            summed(kind, values)
    except trapped_t:
        return "integer_overflow"
    return 0


def placed(kind, place):
    values = drawn(kind, max(1 if place.fixed else 0, R.choice((0, 1, 2, 3, R.randrange(4, 9)))))
    before, after = (drawn(kind, edge) for edge in place.edges)
    whole = before + values + after
    collection = f"[{len(whole)}]{kind.name}" if place.fixed else f"[]{kind.name}"

    def told(text):
        return text.replace("COLLECTION", collection).replace("TYPE", kind.name).replace("COUNT", str(len(values)))

    steps = steps_t()
    lines, filled = calls(kind, told(place.at), values, kind.draw(), steps, place.writes)
    lines = "\n".join(lines)
    text = kind.head + told(place.head) + made_of(kind, collection, whole)
    main = told(place.before) + "\nwrong := 0\n"
    if place.work is None:
        main += lines + "\n"
    elif place.work[0] == "this":
        text += "box.work :: mutable function() int {\n    wrong := 0\n" + indented(lines, 1) + "    return wrong\n}\n\n"
        main += "wrong |= b.work()\n"
    elif place.name == "captured":
        main += place.work[0] + "\n    found := 0\n" + indented(lines.replace("wrong", "found"), 1) + "    return found\n" + place.work[1] + "\n"
    elif place.work[0].endswith("{"):
        main += place.work[0] + "\n" + indented(lines, 2) + place.work[1] + "\n"
    else:
        text += f"work :: function({told(place.work[0])}) int {{\n    wrong := 0\n" + indented(lines, 1) + "    return wrong\n}\n\n"
        main += f"wrong |= work({told(place.work[1])})\n"
    left = whole if filled is None else before + [filled] * len(values) + after
    main += "".join(steps.unless(f"{place.back}[{index}]", kind.text(value)) + "\n" for index, value in enumerate(left))
    if place.kept is not None:
        main += "".join(steps.unless(f"{place.kept}[{index}]", kind.text(value)) + "\n" for index, value in enumerate(whole))
    return program_t(f"{kind.label()}-{place.name}", text + "main :: function() int {\n" + indented(main, 1) + "    return wrong\n}\n", answer_of(kind, values))


def generic(kind):
    """The four of a `[]T` and of a span of it, in a function of any `numeric` type."""
    values, other = drawn(kind, R.randrange(5)), kind.draw()
    answer = answer_of(kind, values)
    total = other if answer != 0 else summed(kind, values)
    text = """held :: function[T: numeric](&mutable values []T, &part span[T], total T, low T, high T, other T) int {
    wrong := 0
    if values.sum() != total || part.sum() != total { wrong |= 1 }
    if (values.min() ?? other) != low || (part.min() ?? other) != low { wrong |= 2 }
    if (values.max() ?? other) != high || (part.max() ?? other) != high { wrong |= 4 }
    values.fill(other)
    for value in values {
        if value != other { wrong |= 8 }
    }
    return wrong
}

"""
    given = ", ".join(kind.text(value) for value in (total, bounded(kind, values, False, other), bounded(kind, values, True, other), other))
    text = kind.head + text + made_of(kind, f"[]{kind.name}", values) + f"main :: function() int {{\n    a := made()\n    b := a\n    return held(&mutable a, b, {given})\n}}\n"
    return program_t(f"{kind.name}-generic", text, answer)


def member(kind):
    """The four through an interface value, whose copy keeps what it held."""
    values, other = drawn(kind, R.randrange(5)), kind.draw()
    steps = steps_t()
    lines, _ = calls(kind, "held", values, other, steps, False)
    answer = answer_of(kind, values)
    text = kind.head + f"whole :: interface {{\n    sum :: function() {kind.name},\n    min :: function() ?{kind.name},\n    max :: function() ?{kind.name},\n    fill :: mutable function(value {kind.name}),\n}}\n\n"
    text += made_of(kind, f"[]{kind.name}", values)
    lines += ["kept := held", f"held.fill({kind.text(other)})"]
    lines += [steps.unless(f"(held.{name}() ?? {kind.text(other)})", kind.text(other)) for name in ("min", "max")]
    if answer == 0:
        lines.append(steps.unless("kept.sum()", kind.text(summed(kind, values))))
    return program_t(f"{kind.name}-member", text + "main :: function() int {\n    held := whole(made())\n    wrong := 0\n" + indented("\n".join(lines), 1) + "    return wrong\n}\n", answer)


def programs(seed):
    R.seed(seed)
    made = [placed(kind, place) for kind in SUMMED + FILLED for place in PLACES if kind.has_sum or place.writes]
    made += [generic(kind) for kind in NUMBERS]
    made += [member(kind) for kind in SUMMED if kind.has_bound]
    constants = [called_for_a_constant(program) for program in made[seed % 3::3][:PLAIN // 3]]
    for program in constants:
        program.answer = "e1802" if program.answer == "integer_overflow" else program.answer
    return made + constants


PLAIN = len(SUMMED) * len(PLACES) + len(FILLED) * sum(place.writes for place in PLACES) + len(NUMBERS) + sum(kind.has_bound for kind in SUMMED)
COUNT = PLAIN + PLAIN // 3
