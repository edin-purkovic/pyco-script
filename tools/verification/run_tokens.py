#!/usr/bin/env python3
# tools/verification/run_tokens.py: the run's VM held token for token (plans/006-abstraction 04 R25, R28).
#
# vm.cpp is built twice (R25): the run's object, with PYCO_SCRIPT_VM_COMPILE_TIME off, and the compile-time object.
# Every charge is a form that is empty in the run's object, so the run's vm.cpp, preprocessed, is the base's token for
# token. Release's object is held byte for byte by compare_code.py; the other presets' objects carry the asserts'
# __LINE__, which a line the forms add moves, so they are held here instead: vm.cpp preprocessed with the macro off in
# both trees, under each configuration the presets build it in (PYCO_SCRIPT_ASSERTS, PYCO_SCRIPT_COVERAGE and
# PYCO_SCRIPT_VM_SWITCH_DISPATCH, each 0 or 1), with the asserts' file and line arguments and the trees' roots written
# as fixed tokens. The sanitize preset's moving storage (PYCO_SCRIPT_MOVED_BELOW, core/containers.h) is off here: every
# line it adds is inside its own `#if`, and it changes the containers of that preset alone, on purpose.
#
# The allowance (R28's order struct): a cut that changes the run's source on purpose names the declarations it changes
# in tools/verification/run_tokens_allowance.txt, whose `cut <name>` line names that cut. It counts only for the cut
# it names, and only when the cut changes the file, so it never stands for a later cut. A difference is allowed when
# every token it adds or removes belongs to a declaration the allowance names: a function's whole definition, a
# struct's, a variable's. A line `<struct>.<field>` names one member alone: a difference in that struct is allowed
# when the struct's tokens in both trees, the named members' declarations taken out, are the same, so a change to any
# other member still refuses (AQ512's `every_row`). Everything else refuses.
#
# Usage:
#   run_tokens.py compare <base tree> <cut tree> <cut name> [<diff file>]
#     prints one line a configuration and a last line `run tokens: held ...` or `run tokens: NOT HELD ...`; exits 1
#     when not held. The diff file, when given, gets every differing hunk once, with its owner and the configurations
#     it is in, for the note.
#   run_tokens.py --self-test <tree> <scratch directory>
#     plants, in copies of the tree's vm.cpp: a line added above an assert (held), the tree at another root (held), a
#     form's argument changed (held), a token changed outside the forms (refused), a declaration changed with and
#     without an allowance naming it (held, refused), an allowance for another cut (refused), the function after one
#     with a default argument changed, with an allowance naming the first alone (refused) and its own (held), and a
#     struct's member added in bytecode.h with an allowance naming that member (held), naming another (refused), and
#     with another member of its struct changed too (refused). And each form of a declaration whose head could end it in
#     the wrong place (AQ676), its owner read alone.
import os
import re
import shutil
import subprocess
import sys

VM = os.path.join("pyco-script", "src", "vm", "vm.cpp")
ALLOWANCE = os.path.join("tools", "verification", "run_tokens_allowance.txt")
CONFIGURATIONS = [(asserts, coverage, switch) for asserts in (0, 1) for coverage in (0, 1) for switch in (0, 1)]
TOKEN = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|[A-Za-z_]\w*|\d[\w.]*|::|->|<<=|>>=|<<|>>|<=|>=|==|!=|&&|\|\||\+\+|--|[-+*/%&|^!=<>]=|\.\.\.|\S')
KEYWORDS_OF_TYPES = ("struct", "class", "enum", "union")


def _preprocessed(tree, configuration):
    asserts, coverage, switch = configuration
    command = ["clang++", "-E", "-P", "-std=c++20", "-arch", "arm64", f"-I{tree}", f"-I{os.path.join(tree, 'pyco-script', 'config')}",
               f"-DPYCO_SCRIPT_ASSERTS={asserts}", f"-DPYCO_SCRIPT_COVERAGE={coverage}", f"-DPYCO_SCRIPT_VM_SWITCH_DISPATCH={switch}",
               "-DPYCO_SCRIPT_MOVED_BELOW=0", os.path.join(tree, VM)]
    result = subprocess.run(command, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
    if result.returncode != 0:
        sys.exit(f"run tokens: {tree}'s vm.cpp did not preprocess: {result.stderr.strip()[:400]}")
    return result.stdout


def _tokens(text, tree):
    root = os.path.realpath(tree)
    tokens = []
    for token in TOKEN.findall(text):
        if token.startswith('"'):
            token = token.replace(root, "<root>").replace(tree, "<root>")
        tokens.append(token)
    # The asserts' file and line (internal.h's PYCO_SCRIPT_ASSERT, the only use of either).
    for index in range(len(tokens) - 4):
        if tokens[index] == "_assert_failed" and tokens[index + 1] == "(" and tokens[index + 2].startswith('"') and tokens[index + 3] == ",":
            tokens[index + 2] = "<file>"
            tokens[index + 4] = "<line>"
    return tokens


NAMED = re.compile(r"[A-Za-z_]\w*$")
NO_PARAMETER_LIST = ("alignas", "decltype", "__attribute__", "noexcept", "requires", "static_assert")


def _past_templates(head):
    # A declaration's head past its `template <...>` headers, whose parameters may hold `class`, `struct` or `=`.
    at = 0
    while head[at:at + 2] == ["template", "<"]:
        angles = 0
        rounds = 0
        for at in range(at + 1, len(head)):
            token = head[at]
            rounds += (token in ("(", "[")) - (token in (")", "]"))
            if rounds == 0:
                angles += (token == "<") - (token == ">") - 2 * (token == ">>")
                if angles <= 0:
                    break
        at += 1
    return head[at:]


def _kind(head):
    # What the declaration whose head this is (its tokens before a `{` outside every bracket) is: an `initializer`, by a
    # `=` outside every bracket, a `function`, by a parameter list, a `type`, by its keyword, or else a `variable`, its
    # initializer in braces alone. A default argument's `=` is inside its parameter list, and a template's parameters
    # are its header's, so neither says anything of the declaration (AQ676).
    depth = 0
    kind = "variable"
    for index, token in enumerate(head):
        before = head[index - 1] if index > 0 else ""
        if token in ("(", "["):
            if token == "(" and depth == 0 and (head[max(index - 2, 0):index - 1] == ["operator"] or (NAMED.match(before) and before not in NO_PARAMETER_LIST)):
                return "function"
            depth += 1
        elif token in (")", "]"):
            depth -= 1
        elif depth == 0 and token == "=" and before != "operator":
            return "initializer"
        elif depth == 0 and token in KEYWORDS_OF_TYPES:
            kind = "type"
    return kind


def _matching(tokens, at):
    # The index of the brace closing the one at `at`.
    depth = 0
    for index in range(at, len(tokens)):
        if tokens[index] == "{":
            depth += 1
        elif tokens[index] == "}":
            depth -= 1
            if depth == 0:
                return index
    return len(tokens) - 1


def _past_brackets(tokens, index):
    # The token after the bracket that closes the one at `index`, or `index` where none opens there.
    depth = 0
    for at in range(index, len(tokens)):
        depth += (tokens[at] in ("(", "[")) - (tokens[at] in (")", "]"))
        if depth == 0:
            return at + (at > index)
    return len(tokens)


def _name(head):
    # A declaration's name from its head (its tokens before its body, its initializer or its `;`).
    depth = 0
    for index, token in enumerate(head):
        if token in ("(", "["):
            if token == "(" and depth == 0 and index > 0 and (re.match(r"[A-Za-z_]\w*$", head[index - 1]) or head[index - 2:index - 1] == ["operator"]):
                if head[index - 1] in ("alignas", "decltype", "__attribute__", "noexcept"):
                    depth += 1
                    continue
                return head[index - 1] if head[index - 2:index - 1] != ["operator"] else "operator" + head[index - 1]
            depth += 1
        elif token in (")", "]"):
            depth -= 1
        elif token == "=" and depth == 0 and head[max(index - 1, 0)] != "operator":
            break
    for index, token in enumerate(head[:-1]):
        if token in KEYWORDS_OF_TYPES:
            at = index + 1
            while at < len(head) and head[at] in ("class", "alignas", "__attribute__", "["):
                # An enum's `class`, or an attribute with its brackets, stands before the name.
                bracketed = at if head[at] == "[" else at + 1
                at = _past_brackets(head, bracketed) if head[at] != "class" else at + 1
            if at < len(head) and re.match(r"[A-Za-z_]\w*$", head[at]):
                return head[at]
    if "using" in head and head.index("using") + 1 < len(head):
        return head[head.index("using") + 1]
    names = [token for token in head if re.match(r"[A-Za-z_]\w*$", token)]
    cut = head.index("=") if "=" in head else len(head)
    names_before = [token for token in head[:cut] if re.match(r"[A-Za-z_]\w*$", token)]
    return (names_before or names or ["<none>"])[-1]


def _owners(tokens):
    # Each token's owner: the namespace-level declaration it belongs to, by name. A namespace's or a linkage block's
    # braces own nothing; everything inside a body is its declaration's. A function ends with its body; an initializer,
    # a type and a variable go on to their `;`. A brace inside a head's brackets, a default argument's, opens no body.
    owners = ["<none>"] * len(tokens)
    index = 0
    start = 0
    depth = 0
    while index < len(tokens):
        token = tokens[index]
        if token in ("(", "["):
            depth += 1
        elif token in (")", "]"):
            depth -= 1
        elif token == "{" and depth > 0:
            index = _matching(tokens, index)
        elif token == "{":
            head = tokens[start:index]
            if "namespace" in head[:2] or (len(head) == 2 and head[0] == "extern" and head[1].startswith('"')):
                owners[start:index + 1] = ["<namespace>"] * (index + 1 - start)
            else:
                end = _matching(tokens, index)
                head = _past_templates(head)
                if _kind(head) != "function":
                    while end + 1 < len(tokens) and tokens[end] != ";":
                        end += 1
                        if tokens[end] == "{":
                            end = _matching(tokens, end)
                owners[start:end + 1] = [_name(head)] * (end + 1 - start)
                index = end
            start = index + 1
        elif token == "}":
            owners[index] = "<namespace>"
            start = index + 1
        elif token == ";" and depth == 0:
            owners[start:index + 1] = [_name(_past_templates(tokens[start:index]))] * (index + 1 - start)
            start = index + 1
        index += 1
    if start < len(tokens):
        owners[start:] = [_name(tokens[start:])] * (len(tokens) - start)
    return owners


def _statements(tokens):
    # The token stream cut after each `;`, `{` and `}`: each piece a tuple, with the index of its first token.
    pieces = []
    starts = []
    start = 0
    for index, token in enumerate(tokens):
        if token in (";", "{", "}"):
            pieces.append(tuple(tokens[start:index + 1]))
            starts.append(start)
            start = index + 1
    if start < len(tokens):
        pieces.append(tuple(tokens[start:]))
        starts.append(start)
    starts.append(len(tokens))
    return pieces, starts


def _differences(base, cut):
    # Hunks in two steps, since difflib over two streams of a few hundred thousand tokens takes minutes: the common
    # head and tail of the streams' statements set aside, difflib over the statements between, and each statement
    # hunk then taken token by token, so a hunk names only the tokens that differ.
    import difflib
    if base == cut:
        return []
    base_pieces, base_starts = _statements(base)
    cut_pieces, cut_starts = _statements(cut)
    head = 0
    while head < min(len(base_pieces), len(cut_pieces)) and base_pieces[head] == cut_pieces[head]:
        head += 1
    tail = 0
    while tail < min(len(base_pieces), len(cut_pieces)) - head and base_pieces[-1 - tail] == cut_pieces[-1 - tail]:
        tail += 1
    matcher = difflib.SequenceMatcher(None, base_pieces[head:len(base_pieces) - tail], cut_pieces[head:len(cut_pieces) - tail], autojunk=False)
    hunks = []
    for kind, i1, i2, j1, j2 in matcher.get_opcodes():
        if kind == "equal":
            continue
        b1, b2 = base_starts[head + i1], base_starts[head + i2]
        c1, c2 = cut_starts[head + j1], cut_starts[head + j2]
        within = difflib.SequenceMatcher(None, base[b1:b2], cut[c1:c2], autojunk=False)
        for inner, k1, k2, l1, l2 in within.get_opcodes():
            if inner != "equal":
                hunks.append((inner, b1 + k1, b1 + k2, c1 + l1, c1 + l2))
    return hunks


def _allowance(base_tree, cut_tree, name):
    path = os.path.join(cut_tree, ALLOWANCE)
    if not os.path.isfile(path):
        return set(), "no allowance"
    text = open(path, encoding="utf-8").read()
    base_path = os.path.join(base_tree, ALLOWANCE)
    if os.path.isfile(base_path) and open(base_path, encoding="utf-8").read() == text:
        return set(), "the allowance unchanged since the base, so not this cut's"
    lines = [line.strip() for line in text.split("\n") if line.strip() and not line.strip().startswith("#")]
    if not lines or lines[0] != f"cut {name}":
        return set(), f"the allowance names {lines[0] if lines else 'no cut'}, not cut {name}"
    return set(lines[1:]), f"the allowance of cut {name}: {', '.join(lines[1:])}"


def _without_members(tokens, owners, owner, members):
    # The tokens of the declarations named `owner`, with each member statement of their bodies (depth 1) whose name is
    # in `members` taken out. A member statement ends at its `;`, or at a body's closing brace that no `;`, `,` or `=`
    # follows (a member function's).
    kept = []
    statement = []
    depth = 0
    own = [token for token, by in zip(tokens, owners) if by == owner]
    for index, token in enumerate(own):
        if depth == 0:
            kept.append(token)
            if token == "{":
                depth = 1
            continue
        if depth == 1 and token == "}" and not statement:
            kept.append(token)
            depth = 0
            continue
        statement.append(token)
        if token == "{":
            depth += 1
        elif token == "}":
            depth -= 1
        following = own[index + 1] if index + 1 < len(own) else ""
        ended = (depth == 1 and token == ";") or (depth == 1 and token == "}" and following not in (";", ",", "="))
        if ended:
            if _name(statement[:-1] if token == ";" else statement) not in members:
                kept.extend(statement)
            statement = []
    kept.extend(statement)
    return kept


def compare(base_tree, cut_tree, name, diff_path=None):
    named, said = _allowance(base_tree, cut_tree, name)
    allowed = {entry for entry in named if "." not in entry}
    members_of = {}
    for entry in named:
        if "." in entry:
            owner, member = entry.split(".", 1)
            members_of.setdefault(owner, set()).add(member)
    held = True
    report = {}
    owners_outside = set()
    owners_within = set()
    for configuration in CONFIGURATIONS:
        base = _tokens(_preprocessed(base_tree, configuration), base_tree)
        cut = _tokens(_preprocessed(cut_tree, configuration), cut_tree)
        hunks = _differences(base, cut)
        base_owners = _owners(base) if hunks else []
        cut_owners = _owners(cut) if hunks else []
        # A struct whose every difference is in its named members: those members' hunks are allowed as the struct's.
        members_only = {owner for owner, members in members_of.items()
                        if hunks and _without_members(base, base_owners, owner, members) == _without_members(cut, cut_owners, owner, members)}
        outside = []
        for kind, i1, i2, j1, j2 in hunks:
            names = set(base_owners[i1:i2]) | set(cut_owners[j1:j2])
            if not names:
                names = {base_owners[min(i1, len(base_owners) - 1)]}
            names = {f"{one}.{'|'.join(sorted(members_of[one]))}" if one in members_only else one for one in names}
            if names <= allowed | {f"{one}.{'|'.join(sorted(members_of[one]))}" for one in members_only}:
                owners_within |= names
            else:
                outside.append((kind, i1, i2, j1, j2, names - allowed))
                owners_outside |= names - allowed
            entry = (f"{kind} in {', '.join(sorted(names))}\n"
                     f"  base: {' '.join(base[max(i1 - 6, 0):i2 + 6])}\n  cut:  {' '.join(cut[max(j1 - 6, 0):j2 + 6])}")
            if entry not in report:
                report[entry] = []
            report[entry].append(configuration)
        state = "identical" if not hunks else (f"{len(hunks)} hunk(s), each within the allowance" if not outside else f"{len(outside)} of {len(hunks)} hunk(s) outside the allowance, in {', '.join(sorted(set().union(*(entry[5] for entry in outside))))}")
        print(f"asserts {configuration[0]}, coverage {configuration[1]}, switch {configuration[2]}: {len(base)} tokens against {len(cut)}, {state}")
        held = held and not outside
    if diff_path:
        with open(diff_path, "w", encoding="utf-8") as out:
            # Each hunk once, with the configurations it is in (most are in all eight).
            for entry, configurations in report.items():
                where = "every configuration" if len(configurations) == len(CONFIGURATIONS) else "; ".join(f"asserts {one[0]} coverage {one[1]} switch {one[2]}" for one in configurations)
                out.write(f"{entry}\n  ({where})\n")
    within = f"; differences within {', '.join(sorted(owners_within))}" if owners_within else ""
    if held:
        print(f"run tokens: held in {len(CONFIGURATIONS)} configurations ({said}){within}")
        return True
    print(f"run tokens: NOT HELD: tokens differ in {', '.join(sorted(owners_outside))} ({said}){within}")
    return False


def _copy(tree, to):
    shutil.rmtree(to, ignore_errors=True)
    for part in ("pyco-script", os.path.join("tools", "verification")):
        if part == "pyco-script":
            shutil.copytree(os.path.join(tree, part), os.path.join(to, part), ignore=shutil.ignore_patterns("*.o", "build"))
        else:
            os.makedirs(os.path.join(to, part), exist_ok=True)


def _edit(tree, old, new, path=VM, count=1):
    full = os.path.join(tree, path)
    text = open(full, encoding="utf-8").read()
    if text.count(old) < 1:
        sys.exit(f"self-test: the plant's text is not in {path}: {old[:80]}")
    open(full, "w", encoding="utf-8").write(text.replace(old, new, count))


# Every form of a declaration whose head could end it in the wrong place (AQ676), each with its name: `_owners` gives it
# every token of its own and the function that follows it every one of its own.
FORMS = (("static void *first(int a, bool kept = false) { return 0; }", "first"),
         ("static bool first(options_t options = {}) { return options.kept; }", "first"),
         ("static bool first(struct node_t *node = nullptr) { return node; }", "first"),
         ("static struct node_t *first(int a) { return 0; }", "first"),
         ("template <class T> static bool first(T *at) { return at; }", "first"),
         ("template <typename T, typename U = pair_t<T, list_t<T>>> static bool first(T *at) { return at; }", "first"),
         ("inline first_t &operator=(first_t &to, int from) { return to; }", "operator="),
         ("static const first_t first[] = {{1}, {2}};", "first"),
         ("static first_t first{1};", "first"),
         ("struct first { int a = 0; void b(int c = 1) { a = c; } } shown;", "first"),
         ("template <typename T> struct first { T a; };", "first"),
         ("struct alignas(sizeof(void *) * 8) first { int a = 0; };", "first"),
         ("struct [[nodiscard]] alignas(64) first final { int a = 0; } shown;", "first"),
         ("enum class first : int { a, b };", "first"),
         ("[[nodiscard]] static first_t first(int a = 1) { return {a}; }", "first"),
         ("template <int N = 3> inline constexpr int first = N;", "first"),
         ("inline namespace one { static void first(int a = 1) { } }", "first"))


def _forms_held():
    # The forms `_owners` gives a wrong owner.
    wrong = []
    for form, name in FORMS:
        own = TOKEN.findall(form)
        after = TOKEN.findall("static void after(int b) { b = 0; }")
        owners = _owners(own + after)
        if owners[len(own):] != ["after"] * len(after) or set(owners[:len(own)]) - {"<namespace>"} != {name}:
            wrong.append(form)
    return wrong


def _quiet(base, cut, name):
    saved = sys.stdout
    sys.stdout = open(os.devnull, "w")
    try:
        return compare(base, cut, name)
    finally:
        sys.stdout.close()
        sys.stdout = saved


def self_test(tree, scratch):
    global CONFIGURATIONS
    configurations = CONFIGURATIONS
    CONFIGURATIONS = [(1, 0, 0)]
    base = os.path.join(scratch, "base")
    _copy(tree, base)
    text = open(os.path.join(base, VM), encoding="utf-8").read()
    assert_line = re.search(r"\n( *)PYCO_SCRIPT_ASSERT\(", text)
    form = re.search(r"PYCO_SCRIPT_VM_ROUTINE_CHARGE\(steps_of\(shape\.stride, STEPS_PER_1024_BYTE\)", text)
    sort = re.search(r"\n        static bool _sort_elements\(", text)
    if not assert_line or not form or not sort:
        sys.exit("self-test: an anchor of the plants is not in vm.cpp")
    failures = _forms_held()
    print(f"self-test: {len(FORMS)} forms of a declaration, each owning its own tokens alone: {len(FORMS) - len(failures)}{', WRONG' if failures else ''}")

    def plant(label, expected, edits, allowance=None, name="self-test", other_root=False):
        cut = os.path.join(scratch, "cut-other-root" if other_root else "cut")
        _copy(base, cut)
        for old, new in edits:
            _edit(cut, old, new)
        if allowance is not None:
            os.makedirs(os.path.join(cut, "tools", "verification"), exist_ok=True)
            open(os.path.join(cut, ALLOWANCE), "w", encoding="utf-8").write(allowance)
        got = _quiet(base, cut, name)
        print(f"self-test: {label}: {'held' if got else 'refused'}{'' if got == expected else ', WRONG'}")
        if got != expected:
            failures.append(label)

    first_assert = assert_line.group(0)
    plant("nothing changed", True, [])
    plant("the tree at another root", True, [], other_root=True)
    plant("a line added above an assert", True, [(first_assert, "\n// a line added above an assert" + first_assert)])
    plant("a form's argument changed", True, [(form.group(0), "PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(shape.stride + 1, STEPS_PER_1024_BYTE)")])
    plant("a token changed outside the forms", False, [("return bytecode::trap_t::none;", "return bytecode::trap_t::out_of_memory;")])
    sort_edit = [(sort.group(0), "\n        static bool _sort_elements([[maybe_unused]] int planted, ")]
    called = re.search(r"_sort_elements\(context, elements", text)
    if not called:
        sys.exit("self-test: _sort_elements' call is not in vm.cpp")
    plant("a declaration changed, no allowance", False, sort_edit)
    plant("a declaration changed, its allowance", True, sort_edit, allowance="# a plant\ncut self-test\n_sort_elements\n")
    plant("a declaration changed, another cut's allowance", False, sort_edit, allowance="cut another\n_sort_elements\n")
    plant("a declaration changed, its allowance, and a token outside", False, sort_edit + [("return bytecode::trap_t::none;", "return bytecode::trap_t::out_of_memory;")],
          allowance="cut self-test\n_sort_elements\n")
    # A function after one with a default argument is its own (AQ676).
    if text.count("PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), pointer, old_bytes, new_bytes") != 1 or not re.search(r"_counted_allocate\([^)]*= false\)", text):
        sys.exit("self-test: an anchor of the default argument's plants is not in vm.cpp")
    after = [("PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), pointer, old_bytes, new_bytes", "PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), pointer, new_bytes, old_bytes")]
    plant("the function after one with a default argument changed, an allowance naming the first", False, after, allowance="cut self-test\n_counted_allocate\n")
    plant("the function after one with a default argument changed, its allowance", True, after, allowance="cut self-test\n_counted_reallocate\n")
    header = os.path.join("pyco-script", "src", "bytecode", "bytecode.h")
    member = re.search(r"\n( *)bool every_row;", open(os.path.join(base, header), encoding="utf-8").read())
    other = open(os.path.join(base, header), encoding="utf-8").read().count("bool debug;") == 1
    if not member or not other:
        sys.exit("self-test: an anchor of the member plants is not in bytecode.h")
    added = [(member.group(0), member.group(0) + member.group(0).replace("every_row", "planted_member"))]

    def plant_header(label, expected, edits, allowance):
        cut = os.path.join(scratch, "cut")
        _copy(base, cut)
        for old, new in edits:
            _edit(cut, old, new, path=header)
        os.makedirs(os.path.join(cut, "tools", "verification"), exist_ok=True)
        open(os.path.join(cut, ALLOWANCE), "w", encoding="utf-8").write(allowance)
        got = _quiet(base, cut, "self-test")
        print(f"self-test: {label}: {'held' if got else 'refused'}{'' if got == expected else ', WRONG'}")
        if got != expected:
            failures.append(label)

    plant_header("a member added, an allowance naming it", True, added, "cut self-test\nbuilder_t.planted_member\nverify_options_t.planted_member\n")
    plant_header("a member added, an allowance naming another", False, added, "cut self-test\nbuilder_t.other_member\nverify_options_t.other_member\n")
    plant_header("a member added and another changed, an allowance naming the first", False,
                 [("bool debug;", "uint32_t debug;")] + added,
                 "cut self-test\nbuilder_t.planted_member\nverify_options_t.planted_member\n")
    CONFIGURATIONS = configurations
    if failures:
        print(f"self-test: FAILED: {', '.join(failures)}")
        return False
    print("self-test: passed")
    return True


def main():
    arguments = sys.argv[1:]
    if len(arguments) == 3 and arguments[0] == "--self-test":
        sys.exit(0 if self_test(os.path.realpath(arguments[1]), os.path.realpath(arguments[2])) else 1)
    if len(arguments) in (4, 5) and arguments[0] == "compare":
        sys.exit(0 if compare(arguments[1], arguments[2], arguments[3], arguments[4] if len(arguments) == 5 else None) else 1)
    sys.exit("usage: run_tokens.py compare <base tree> <cut tree> <cut name> [<diff file>] | --self-test <tree> <scratch>")


if __name__ == "__main__":
    main()
