"""tests/answers/left_out.py: a struct's literal by which of its fields it gives, in every order's two ends and every
place a literal is written. A field left out has its default, one of a scalar, a string, an array and a struct, or zero;
a value may read, or change, what stands in the place the literal is assigned to. `main` gives 0, or the number of the
first that is wrong: the place's subset of fields, 1 to 32, forward, and 33 to 64 with the fields given last to first.

Written by the compiler's author from the specification."""
from program import called_for_a_constant, program_t

COUNT = 36
FIELDS = ("hp", "steps", "name", "tags", "inside")
DEFAULTS = {"hp": 100, "steps": 0, "name": "abc", "tags": (4, 5), "inside": (3, 0)}
HEAD = """inner :: struct { a int = 3, b int }

unit :: struct {
    hp int = 100,
    steps int,
    name string = "abc",
    tags []int = [4, 5],
    inside inner,
}

holder :: struct { before int, held unit, after int }

is_it :: function(& u unit, hp int, steps int, name string, & tags []int, a int, b int) bool {
    return u.hp == hp && u.steps == steps && u.name == name && u.tags == tags && u.inside.a == a && u.inside.b == b
}

old :: function(x int) unit {
    u := unit{}
    u.hp = x + 11
    u.steps = x + 22
    u.name = "old{x}"
    u.tags = [x, 7]
    u.inside.a = x + 33
    u.inside.b = x + 44
    return u
}

bumped :: function(&mutable u unit) int {
    u.hp += 1000
    u.steps += 2000
    u.name += "!"
    u.tags.push(9)
    u.inside.b += 3000
    return u.hp
}

"""
X = 5
OLD = {"hp": X + 11, "steps": X + 22, "name": f"old{X}", "tags": (X, 7), "inside": (X + 33, X + 44)}
# each: a field to its value's text, `@` the place, and what it is worked out to be
CONSTANT = {"hp": ("6", 6), "steps": ("7", 7), "name": ('"q"', "q"), "tags": ("[8]", (8,)), "inside": ("inner { .b = 9 }", (3, 9))}
LIVE = {"hp": ("x + 1", X + 1), "steps": ("x + 2", X + 2), "name": ('"n{x}"', f"n{X}"), "tags": ("[x, x + 1, 2]", (X, X + 1, 2)), "inside": ("inner { .a = x, .b = x + 9 }", (X, X + 9))}


def itself(was):
    """Each value read from the place, `was` what it holds."""
    return {
        "hp": ("@.steps + 1", was["steps"] + 1),
        "steps": ("@.hp", was["hp"]),
        "name": ('@.name + "z"', was["name"] + "z"),
        "tags": ("@.tags", was["tags"]),
        "inside": ("inner { .a = @.inside.b, .b = @.inside.a }", (was["inside"][1], was["inside"][0])),
    }


def moving(was, order):
    """Each value read from the place after the ones before it changed it, `hp`'s by a call that writes it whole."""
    was = dict(was)
    made = {}
    for field in order:
        if field == "hp":
            was = {"hp": was["hp"] + 1000, "steps": was["steps"] + 2000, "name": was["name"] + "!", "tags": was["tags"] + (9,), "inside": (was["inside"][0], was["inside"][1] + 3000)}
            made[field] = ("bumped(&mutable @)", was["hp"])
        else:
            made[field] = itself(was)[field]
    return made


def text(value):
    return '"' + value + '"' if isinstance(value, str) else str(value)


# each: the function's lines around `$`, the literal, and the place's name; what the place held, None for nothing
PLACES = {
    "returned": ("    return $\n", None, CONSTANT, None),
    "live": ("    return $\n", None, LIVE, None),
    "local": ("    total := x\n    u := $\n    total += 1\n    return u\n", None, LIVE, None),
    "over": ("    u := old(x)\n    kept := u\n    u = $\n    assert(kept == old(x))\n    return u\n", "u", LIVE, OLD),
    "itself": ("    u := old(x)\n    u = $\n    return u\n", "u", itself, OLD),
    "moving": ("    u := old(x)\n    u = $\n    return u\n", "u", moving, OLD),
    "element": ("    us := [unit{}, old(x), unit{}]\n    us[x - 4] = $\n    assert(us[0] == unit{} && us[2] == unit{})\n    return us[1]\n", "us[1]", itself, OLD),
    "field": ("    h := holder { .before = x, .after = x + 1, .held = old(x) }\n    h.held = $\n    assert(h.before == x && h.after == x + 1)\n    return h.held\n", "h.held", itself, OLD),
    "looped": ("    u := old(x)\n    for _ in 0 ..< 3 {\n        u = $\n    }\n    return u\n", "u", itself, OLD),
}


def programs():
    made = []
    for place, (body, name, values, was) in PLACES.items():
        for backward in (False, True):
            functions, checks = "", ""
            for subset in range(32):
                given = [field for at, field in enumerate(FIELDS) if subset >> at & 1]
                given = given[::-1] if backward else given
                left = dict(was) if was else None
                for _ in range(3 if place == "looped" else 1):
                    gives = values(left, given) if values is moving else values(left) if values is itself else values
                    left = dict(DEFAULTS, **{field: gives[field][1] for field in given})
                inside = ", ".join(f".{field} = {gives[field][0].replace('@', name or '')}" for field in given)
                literal = f"unit {{ {inside} }}" if given else "unit{}"
                number = subset + 1 + (32 if backward else 0)
                functions += f"at_{number} :: function(x int) unit {{\n{body.replace('$', literal)}}}\n\n"
                tags = "[" + ", ".join(str(tag) for tag in left["tags"]) + "]"
                checks += f"    if !is_it(at_{number}({X}), {left['hp']}, {left['steps']}, {text(left['name'])}, {tags}, {left['inside'][0]}, {left['inside'][1]}) {{\n        return {number}\n    }}\n"
            program = program_t(f"{place}-{'backward' if backward else 'forward'}", f"{HEAD}{functions}main :: function() int {{\n{checks}    return 0\n}}\n", 0)
            made += [program, called_for_a_constant(program)]
    return made
