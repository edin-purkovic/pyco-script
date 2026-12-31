#!/usr/bin/env python3
# tools/verification/charging_lines.py: the charging VM's second list (plans/006-abstraction 04 R25, R26, R28).
# vm.cpp is built twice, the run's object with PYCO_SCRIPT_VM_CHARGING 0 and the compile-time one with it 1, and
# every line that differs between them is one of the second list's forms. This prints the list, every use of every form
# with the routine it stands in, each `#if` block and each `_charge_*` helper with its body's lines, so a changed charge
# shows in the list's diff; and it refuses, exit 1, anything else that names the macro or a form:
#   - the macro only as `#if PYCO_SCRIPT_VM_CHARGING` or `#if !PYCO_SCRIPT_VM_CHARGING`, never in `#ifdef`,
#     `#elif`, an expression or with an `#else`; vm.cpp's default (`#if !defined(...)` then `#define ... 0`) and a
#     header's guard `#if !defined(PYCO_SCRIPT_VM_CHARGING)` (R26 (d), -Wundef) the only `defined` spellings;
#   - a `#if PYCO_SCRIPT_VM_CHARGING` block one of: the forms' definitions, the namespace's open or close, a
#     block of `_charge_*` helpers and nothing else, or one of the statement blocks R25 names (KNOWN_BLOCKS), by its
#     routine;
#   - a `#if !PYCO_SCRIPT_VM_CHARGING` block the forms' empty definitions or run-only functions (RUN_ONLY);
#   - a helper's parameters each a scalar by value or a pointer or a reference to const; a helper named only inside a
#     form's argument or another helper (R26 (a));
#   - each form where it may stand (FORMS' places): a handler's CHARGE in a row's body or `_execute`, a routine's
#     charge in a routine whose result can say that a budget ran out or in a call's entry, ENTRY_HOLD in a row's
#     out-of-line entry, ORDER_COUNT in a comparator, the order's members and fields in the sort's order alone,
#     STRETCHES, ARRIVED, HELD and END_HELD in a handler or `_execute`, ROUTINE_HELD in a call's entry (R30,
#     plans/007-boundary 06 G5), OWED_UNITS in a routine whose result can't and OWE in either (AQ517), OWED_BEFORE and
#     OWED_CHARGED around the counts of elements a routine or its caller has charged by their number (AQ660), ENTERED
#     and TURN where an entry or a batch's element starts, and HOST_CALLED and HOST_RETURNED around a host's function
#     (06 B5, B8);
#   - AQ664's counts and the allocator of a counted block in a routine, each the run's own expression in the run's VM;
#   - the forms' own locals (`pyco_script_charged_steps`, `pyco_script_settled_<name>`) named outside the forms'
#     definitions (R28 item 1);
#   - R30's block made and AQ517's walks: a write to the count's members (counter_t's `owed`, `inner`, `counting`,
#     `storing`) anywhere but the one routine that owes (`_owe`), its one settle (`_charge_owed`) and `_open_entry`, where the
#     counting allocator is put in front of the run's allocator and nothing is owed yet (MEMBER_WRITES); an allocation in
#     vm.cpp through another allocator than the run's, which the counting allocator sees, but the context's own storage
#     in the routines KEPT_ROUTINES names; and, in every file that defines a function vm.cpp hands the run's allocator
#     to (an argument, or a string builder made on it), an allocation from the heap (`heap_allocator()`, a null
#     allocator), which the counting allocator would not see;
#   - and, no charge but a line of vm.cpp all the same (plans/008-speed 01 L3): a row's code on the second page read off
#     its word anywhere but where a row is dispatched or its `c` read (ROW_CODE_READERS). A row moved to the first page
#     has another byte there, so a body tells its row by `row_opcode`.
# Usage: python3 -I tools/verification/charging_lines.py [--source <library's src>] <vm.cpp> [<header>...]
#        python3 -I tools/verification/charging_lines.py --coverage <export.json> --reasons <file> <vm.cpp>
#        python3 -I tools/verification/charging_lines.py --self-test [<tree>]
# The library's sources, where the files handed the run's allocator are found, default to vm.cpp's grandparent.
#
# `--coverage` (006/05 R2) holds the charge sites, every use of a form that runs, to the generated programs:
# <export.json> is `llvm-cov export` of the generator run's own profile. A site's count is the sum over the function
# records of the charging object (their mangled names hold its namespace; the run object's, whose lines are the
# same, never count): of the expansion region at the form's own line and column, where its macro begins a statement, or
# of the innermost code region around it, where it stands among a call's arguments. A routine made for several types has
# a record for each, and they sum. A site at none fails unless <file> names it with its reason, a line
# `<routine> <form> <reason>`, the form without its prefix and with `#<k>` after it when the routine uses it more than
# once (the k-th use, so no line number is kept); a site so named that ran fails as stale, and a name of no site fails.
# DECLARING's forms declare a parameter or a member: nothing of theirs runs, and they are no sites.
import contextlib
import functools
import io
import json
import os
import re
import sys
import tempfile

MACRO = 'PYCO_SCRIPT_VM_CHARGING'

# Each form, and where it may stand: the kinds of place `_place` gives a line.
FORMS = {
    'PYCO_SCRIPT_VM_CHARGE': {'handler'},
    'PYCO_SCRIPT_VM_ROUTINE_CHARGE': {'routine', 'call-entry'},
    'PYCO_SCRIPT_VM_OPERATION_UNITS': {'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_UNITS_PARAMETER': {'signature'},
    'PYCO_SCRIPT_VM_UNITS_ARGUMENT': {'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_UNITS_ADD': {'unstepped'},
    'PYCO_SCRIPT_VM_ROUTINE_SETTLE': {'routine'},
    'PYCO_SCRIPT_VM_ROUTINE_COUNT': {'routine'},
    'PYCO_SCRIPT_VM_ORDER_MEMBERS': {'order'},
    'PYCO_SCRIPT_VM_ORDER_FIELDS': {'unstepped'},
    'PYCO_SCRIPT_VM_ORDER_COUNT': {'comparator'},
    'PYCO_SCRIPT_VM_ENTRY_HOLD': {'counted-entry'},
    # R30, 007/06 G5: a stretch's work where a run arrives, and the count held to its budget.
    'PYCO_SCRIPT_VM_STRETCHES': {'handler'},
    'PYCO_SCRIPT_VM_ARRIVED': {'handler'},
    'PYCO_SCRIPT_VM_HELD': {'handler'},
    'PYCO_SCRIPT_VM_ROUTINE_HELD': {'call-entry'},
    'PYCO_SCRIPT_VM_END_HELD': {'handler'},
    # 007/06 B5, B8: a host's entry, or a batch's next element, and a call of a function of the host's.
    'PYCO_SCRIPT_VM_ENTERED': {'unstepped'},
    'PYCO_SCRIPT_VM_TURN': {'unstepped'},
    'PYCO_SCRIPT_VM_HOST_CALLED': {'routine'},
    'PYCO_SCRIPT_VM_HOST_RETURNED': {'routine'},
    # 007/06 G7: a read or a write of a large block's element, and a block the counting allocators don't see go.
    'PYCO_SCRIPT_VM_FAR': {'handler', 'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_FAR_ELEMENT': {'handler', 'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_FREED': {'unstepped'},
    # AQ517: what a routine that can't trap owes where the count is next held.
    'PYCO_SCRIPT_VM_OWED_UNITS': {'unstepped'},
    'PYCO_SCRIPT_VM_OWE': {'unstepped'},
    # AQ660: the counts of elements charged by their number, owed no second time.
    'PYCO_SCRIPT_VM_OWED_BEFORE': {'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_OWED_CHARGED': {'routine', 'unstepped'},
    # AQ664: what a value's block counts toward the memory limit, and the allocator it comes from.
    'PYCO_SCRIPT_VM_STRING_COUNT': {'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_ARRAY_COUNT': {'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_MAP_COUNT': {'routine', 'unstepped'},
    'PYCO_SCRIPT_VM_BLOCK_ALLOCATOR': {'routine', 'unstepped'},
    # 007/06 B4: the allocator behind the count, for what stands past the entry, and around the release of another's.
    'PYCO_SCRIPT_VM_RUN_ALLOCATOR': {'unstepped'},
    'PYCO_SCRIPT_VM_BLOCKS_OF': {'unstepped'},
    'PYCO_SCRIPT_VM_BLOCKS_AGAIN': {'unstepped'},
    'PYCO_SCRIPT_VM_UNPLACED': {'handler'},
    # 008/04 U3, U4: a round that does the rows after its step too.
    'PYCO_SCRIPT_VM_AT_ONCE': {'handler'},
}
# The forms that declare and do not run (`--coverage`), and those that stand among a call's arguments.
DECLARING = ('PYCO_SCRIPT_VM_UNITS_PARAMETER', 'PYCO_SCRIPT_VM_ORDER_MEMBERS', 'PYCO_SCRIPT_VM_STRETCHES')
AMONG_ARGUMENTS = ('PYCO_SCRIPT_VM_UNITS_ARGUMENT', 'PYCO_SCRIPT_VM_ORDER_FIELDS', 'PYCO_SCRIPT_VM_STRING_COUNT', 'PYCO_SCRIPT_VM_ARRAY_COUNT', 'PYCO_SCRIPT_VM_MAP_COUNT',
                   'PYCO_SCRIPT_VM_BLOCK_ALLOCATOR', 'PYCO_SCRIPT_VM_RUN_ALLOCATOR', 'PYCO_SCRIPT_VM_TURN', 'PYCO_SCRIPT_VM_UNPLACED', 'PYCO_SCRIPT_VM_AT_ONCE')
# The charging object's namespace in a mangled name.
CHARGING_RECORD = 'N11pyco_script2vm8charging'
# llvm-cov's region: its start's line and column, its end's, its count, its file's index in the record's files, the
# file it expands to, and its kind, 0 code and 1 an expansion.
CODE_REGION, EXPANSION_REGION = 0, 1
# The macros whose lines stand elsewhere than where they are defined: each with the place it expands in. The branches'
# handlers, a body their five formats share (a macro named PYCO_SCRIPT_VM_BODY_<format> is a handler by its name).
MACRO_PLACES = {('PYCO_SCRIPT_VM_BRANCH', None): ('handler', 'PYCO_SCRIPT_VM_BRANCH')}
# The forms whose arguments may name a helper.
CHARGING = ('PYCO_SCRIPT_VM_CHARGE', 'PYCO_SCRIPT_VM_ROUTINE_CHARGE', 'PYCO_SCRIPT_VM_ROUTINE_COUNT', 'PYCO_SCRIPT_VM_UNITS_ADD',
            'PYCO_SCRIPT_VM_ORDER_COUNT', 'PYCO_SCRIPT_VM_OWE', 'PYCO_SCRIPT_VM_FAR')
# R25's statement blocks under `#if PYCO_SCRIPT_VM_CHARGING`, by the routine each stands in.
KNOWN_BLOCKS = {'_call_built_in': "the text form's room and its written bytes (R24 kind A)",
                '_execute': "a call's depth asked before its work is held, since a call not made is none (plans/008-speed 03 T13), and inlined calls asked one by one, since each is where it may end (T19)",
                '_open_entry': "the counting allocator put in front of the run's allocator, its count from none (R30)"}
# R30's counting allocator and the count itself, a charging block of these functions alone.
COUNTING = {'_owe', '_worked', '_work_left', '_blocks_of', '_far_forgotten', '_far_freed', '_hold_pages', '_far_read', '_counts_standing', '_owed_charged', '_block_made', '_storing_allocate', '_storing_reallocate', '_storing_free', '_counting_allocate', '_counting_reallocate', '_counting_free'}
# The one directive its block may hold, and its end (AQ596): moving storage (core/containers.h) asks again for the size a
# block has, and that move is none of the run's.
COUNTING_DIRECTIVES = ['#if PYCO_SCRIPT_MOVED_BELOW', '#endif']
# The writes to the count's members R30 allows, each (member, routine) once.
MEMBER_WRITES = {('owed', '_owe'), ('owed', '_owed_charged'), ('owed', '_charge_owed'), ('owed', '_open_entry'), ('inner', '_open_entry'), ('inner', '_blocks_of'), ('counting', '_open_entry'), ('storing', '_open_entry'),
                 # vm.h's one maker of a count, from none.
                 ('owed', 'run_counter'), ('inner', 'run_counter'), ('counting', 'run_counter'), ('storing', 'run_counter')}
MEMBER_WRITE = re.compile(r'(?:->|\.)\s*(owed|inner|counting|storing)\s*(?:=(?!=)|\+=|-=|\+\+|--)|(?:\+\+|--)\s*[\w>.\-]*?(?:->|\.)(owed|inner|counting|storing)\b')
# The routines that allocate the context's own storage, its stacks, its frames' memory and a trap's message, which no
# constant's value lives in (frames' words are charged as R24's frame word); every other allocation in vm.cpp goes
# through the run's allocator.
KEPT_ROUTINES = {'_hold_pages': 'the table of the last pages read', '_take_message': "a trap's message", '_next_chunk': "the frames' memory", '_grow_registers': 'the register stack', '_grow_frames': 'the frame stack',
                 'create': "the context's stacks and first chunk", 'shrink': "the context's stacks", '_room_for_made': "the list of what stands on a context", '_kept_bytes': "what an entry leaves its host", 'set_message': "a breach's message"}
# What vm.cpp may hand the run's allocator, or a builder made on it, to without its being an allocator's user: core's
# free and destroy, which only give back, and the C library's copies.
NOT_ALLOCATING = {'allocate', 'reallocate', 'free', 'destroy', 'memcpy', 'memmove', 'memset', 'static_cast', 'if', 'while', 'return'}
ALLOCATION = re.compile(r'\bcore::(allocate|reallocate)\s*\(\s*([^,]+?)\s*,')
COUNTED_ALLOCATORS = {'context->run_allocator', 'PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept)', 'counter->inner'}
HEAP = re.compile(r'\bheap_allocator\s*\(\s*\)|\b(?:allocate|reallocate)\s*\(\s*(?:nullptr|0)\s*,|\.allocator\s*=\s*(?:nullptr|0)\b')
# The functions the run's object alone defines, each under `#if !PYCO_SCRIPT_VM_CHARGING`.
# What the public header's functions call inside a call of the host's, which a constant's run never makes
# (plans/007-boundary 02 B8), is all of it such.
RUN_ONLY = ('interrupt', 'dispatch_name', 'host_call_place', 'trap_frame', 'set_message', '_room_for_made', '_is_between', '_begin_making', '_end_making', '_hold_made', '_moved_under', '_made_string', '_make_text', 'make_string',
            '_made_array', 'make_array', '_part_operand', '_inserted_entry', 'insert_entry', 'give_string', 'give_record', 'store_value', 'renew_value', '_renew_entries', 'own_elements',
            'next_entry',
            # An entry by its values' addresses, which a constant's run is never (plans/007-boundary 03-2).
            '_kept_bytes', '_is_span', '_span_at', '_may_be_read', 'is_lent_on', '_is_in_place', '_kept_copy', '_take_own', '_take_values', '_give_scalars', '_give_kept', '_make_rows', 'enter', '_bound', '_is_elements', '_next_element', '_asks_program', '_flat_words', '_is_certain', '_give_plainly', '_bound_short', '_bound_plainly', '_next_plainly', '_kept_elements', '_own_text', '_take_element', 'elements_given', 'enter_batch', 'find_given', '_begin_standing', '_next_standing', '_next_listed', '_next_lent', '_keyed', '_listed_count', '_count_of', '_reach', '_meet', '_meet_held', '_read_waiting', 'is_reached', '_count_reach', '_is_anothers_block', 'is_anothers', 'is_given_anothers', '_held_as', '_held', 'held_by', 'string_held',
            'retain_value', 'release_value', 'write_constant', 'new_string', 'release_string', 'release_results', 'note_copy', 'hold_counted')
LOCALS = re.compile(r'\bpyco_script_(charged_steps|settled_\w+)\b')
ROW_CODE = re.compile(r'(?:\bword|\bpc\[0\]|\*pc)\)?\s*>>\s*24\b')
ROW_CODE_READERS = {'_c', '_case_of', 'PYCO_SCRIPT_VM_EXTENDED'}
HELPER = re.compile(r'^\s*static\s+uint64_t\s+(_charge_\w+)\s*\((.*)\)\s*$')
FORM_USE = re.compile(r'\b(PYCO_SCRIPT_VM_[A-Z_]+)\b')
# A function's head: a line at the namespace's indent, 8 columns, that is no statement, naming the function before its
# parameters' `(`.
FUNCTION = re.compile(r'^ {8}(?!return\b|if\b|for\b|while\b|switch\b|case\b|else\b|do\b|template\b|struct\b|using\b|namespace\b)'
                      r'[A-Za-z_][\w:<>,\* &]*?\b(\w+)\s*\(')


def _scalar_or_const(parameter):
    parameter = parameter.strip()
    if parameter == '' or parameter.startswith('PYCO_SCRIPT_VM_'):
        return True
    if '*' in parameter or '&' in parameter:
        return parameter.startswith('const ') and parameter.count('*') <= 1 and '* const' not in parameter
    return re.match(r'^(u?int(8|16|32|64)_t|bool|size_t|float(32|64)_t|bytecode::[\w:]+_t|opcode_t)\s+\w+$', parameter) is not None


def _parameters(text):
    depth = 0
    out = []
    current = ''
    for character in text:
        if character in '(<':
            depth += 1
        elif character in ')>':
            depth -= 1
        if character == ',' and depth == 0:
            out.append(current)
            current = ''
        else:
            current += character
    out.append(current)
    return [p for p in out if p.strip() != '']


@functools.lru_cache(maxsize=None)
def _code(line):
    # The line without its comment: a `//` outside a string or a character. Cached, a function of its line alone: the
    # helpers' scan reads the file once a helper, and the self-test reads it once a plant.
    out = ''
    quote = None
    index = 0
    while index < len(line):
        character = line[index]
        if quote:
            out += character
            if character == '\\':
                out += line[index + 1:index + 2]
                index += 2
                continue
            if character == quote:
                quote = None
        elif character in '"\'':
            quote = character
            out += character
        elif line.startswith('//', index):
            break
        else:
            out += character
        index += 1
    return out


class _Reader:
    def __init__(self, path, header):
        self.path = path
        self.header = header
        self.lines = open(path).read().split('\n')
        self.failures = []
        self.listed = []
        self.sites = []  # each use of a form: (line, column, routine, form)
        self.writes = []
        self.defining = set()  # the lines of the forms' own definitions, which may name a helper

    def fail(self, number, why):
        self.failures.append(f'{self.path}:{number}: {why}')

    def run(self):
        stack = []          # the open conditionals: (kind, number), kind 'on', 'off' or 'other'
        block_kind = None   # the open charging block's kind
        routine = '(file)'
        place = 'file'
        in_define = None    # the macro being defined, while its lines continue
        helpers = {}
        helper_body = None
        self.places = self._places()
        for number, raw in enumerate(self.lines, 1):
            code = _code(raw)
            stripped = code.strip()
            continued = in_define is not None
            if continued:
                defining = in_define
                if not raw.rstrip().endswith('\\'):
                    in_define = None
            elif stripped.startswith('#define '):
                defining = stripped.split()[1].split('(')[0]
                if raw.rstrip().endswith('\\'):
                    in_define = defining
            else:
                defining = None
            if defining in FORMS:
                self.defining.add(number)
            # where the line stands
            if defining and defining.startswith('PYCO_SCRIPT_VM_BODY_'):
                place, routine, in_signature = 'handler', defining, False
            else:
                place, routine, in_signature = self.places[number]
                expands = MACRO_PLACES.get((defining, routine)) or MACRO_PLACES.get((defining, None))
                if expands:
                    (place, routine), in_signature = expands, False
            # the macro itself
            if MACRO in code:
                self._macro(number, stripped, stack)
            if stripped.startswith('#if'):
                if re.fullmatch(r'#if\s+' + MACRO, stripped):
                    stack.append(('on', number))
                    block_kind = self._block_kind(number)
                    if block_kind is None:
                        self.fail(number, f'a charging block that is none of the second list\'s kinds, in {routine}')
                    elif block_kind == 'statements' and routine not in KNOWN_BLOCKS:
                        self.fail(number, f'a charging statement block in {routine}, which R25 does not name')
                    self.listed.append((number, routine, f'#if {MACRO} ({block_kind}{": " + KNOWN_BLOCKS[routine] if block_kind == "statements" and routine in KNOWN_BLOCKS else ""})'))
                elif re.fullmatch(r'#if\s+!' + MACRO, stripped):
                    stack.append(('off', number))
                    off = self._off_kind(number)
                    if off is None:
                        self.fail(number, 'a run-only block that is neither the forms\' empty definitions nor one of RUN_ONLY\'s functions')
                    self.listed.append((number, routine, f'#if !{MACRO} ({off})'))
                else:
                    stack.append(('other', number))
                continue
            if stripped.startswith('#else') or stripped.startswith('#elif'):
                if stack and stack[-1][0] in ('on', 'off'):
                    self.fail(number, 'an #else or #elif of a charging block')
                continue
            if stripped.startswith('#endif'):
                if stack:
                    kind, _ = stack.pop()
                    if kind == 'on':
                        block_kind = None
                continue
            inside = next((k for k, _ in reversed(stack) if k in ('on', 'off')), None)
            # the forms' locals
            if LOCALS.search(code) and not (defining and defining in FORMS):
                self.fail(number, f'a form\'s own local named outside the forms\' definitions: {LOCALS.search(code).group(0)}')
            # a row's code read off its word
            if ROW_CODE.search(code) and (defining or routine) not in ROW_CODE_READERS:
                self.fail(number, f'a row\'s code read off its word in {defining or routine}, where `row_opcode` tells the row on either page')
            # helpers
            match = HELPER.match(code)
            if inside == 'on' and match:
                name = match.group(1)
                for parameter in _parameters(match.group(2)):
                    if not _scalar_or_const(parameter):
                        self.fail(number, f'helper {name}\'s parameter `{parameter.strip()}` is neither a scalar by value nor a pointer or a reference to const')
                helpers[name] = number
                helper_body = (name, number, [])
            elif inside == 'on' and block_kind == 'helpers' and helper_body is None and stripped not in ('', '}') and not stripped.startswith('//'):
                self.fail(number, f'a definition other than a helper under a helper block: `{stripped[:60]}`')
            if helper_body is not None:
                helper_body[2].append(raw.rstrip())
                if raw.startswith('        }'):
                    self.listed.append((helper_body[1], helper_body[0], 'helper:\n' + '\n'.join('        ' + l for l in helper_body[2])))
                    helper_body = None
            # R30's count: its members' writes, and every allocation through the run's allocator
            for match in MEMBER_WRITE.finditer(code):
                member = match.group(1) or match.group(2)
                if (member, routine) not in MEMBER_WRITES:
                    self.fail(number, f'a write to the count\'s `{member}` in {routine}, which R30 does not allow')
                self.writes.append((member, routine, number))
                self.listed.append((number, routine, f'counter_t.{member} written'))
            allocation = ALLOCATION.search(code)
            if allocation and not self.header:
                given = allocation.group(2).strip()
                if given in COUNTED_ALLOCATORS:
                    pass
                elif given in ('context->allocator', 'options.allocator') and routine in KEPT_ROUTINES:
                    self.listed.append((number, routine, f'the context\'s own storage ({KEPT_ROUTINES[routine]})'))
                else:
                    self.fail(number, f'an allocation in {routine} through `{given}`, which the counting allocator does not see')
            # forms
            if defining and defining in FORMS:
                continue
            for use in FORM_USE.finditer(code):
                form = use.group(1)
                if form not in FORMS:
                    continue
                self.sites.append((number, use.start() + 1, routine, form))
                kind = 'signature' if in_signature else place
                if kind not in FORMS[form]:
                    self.fail(number, f'{form} in {routine}, a place of kind {kind}, where it may not stand ({", ".join(sorted(FORMS[form]))})')
                self.listed.append((number, routine, form))
        # helpers named only inside a charging form's argument or another helper
        for name, defined in helpers.items():
            for number, raw in enumerate(self.lines, 1):
                code = _code(raw)
                if number == defined or not re.search(r'\b' + name + r'\b', code) or number in self.defining:
                    continue
                if not self._in_charge(number, name):
                    self.fail(number, f'helper {name} named outside a charge\'s argument or another helper')
        # each allowed write once
        for member, routine in MEMBER_WRITES:
            count = sum(1 for m, r, _ in self.writes if (m, r) == (member, routine))
            if not self.header and count > 1:
                self.fail(0, f'the count\'s `{member}` written {count} times in {routine}, where R30 allows one')
        return self

    def handed(self):
        # The functions vm.cpp hands the run's allocator to: a call with `context->run_allocator` among its arguments
        # (NOT_ALLOCATING's taken out), and a call given `&<builder>` of a string builder made on it.
        names = set()
        builders = set()
        for raw in self.lines:
            code = _code(raw)
            made = re.search(r'string_builder_t\s+(\w+)\s*=\s*\{\s*\.bytes\s*=\s*\{\s*\.allocator\s*=\s*context->run_allocator', code)
            if made:
                builders.add(made.group(1))
        for raw in self.lines:
            code = _code(raw)
            for at in [m.start() for m in re.finditer(r'context->run_allocator', code)] + [m.start() for b in builders for m in re.finditer(r'&' + b + r'\b', code)]:
                depth = 0
                index = at - 1
                while index >= 0:
                    if code[index] == ')':
                        depth += 1
                    elif code[index] == '(':
                        if depth == 0:
                            callee = re.search(r'([\w:]+)(?:<[^<>]*>)?\s*$', code[:index])
                            if callee:
                                name = callee.group(1).split('::')[-1]
                                if name not in NOT_ALLOCATING:
                                    names.add(name)
                            break
                        depth -= 1
                    index -= 1
        return sorted(names)


    def _places(self):
        # Each line's place: (kind, routine, in its signature). A head opens at FUNCTION and its signature runs to the
        # line that opens its body; a head that ends in `;` is a declaration, and nothing. A struct at the namespace's
        # indent is a place of its own, the sort's order the one ORDER_MEMBERS may stand in.
        places = [('file', '(file)', False)]
        place, routine = 'file', '(file)'
        head = None  # the head's lines while its signature is open
        for raw in self.lines:
            code = _code(raw)
            if head is not None:
                head.append(code)
                if code.rstrip().endswith(';') and not code.strip().startswith('PYCO_SCRIPT_') and '{' not in code:
                    head = None
                    places.append((place, routine, False))
                    continue
                places.append((place, routine, '{' not in code))
                if '{' in code:
                    place = self._kind(' '.join(head), routine)
                    places[-1] = (place, routine, code.strip() != '{')
                    head = None
                continue
            match = FUNCTION.match(code)
            struct = re.match(r'^ {8}struct (\w+)', code)
            if match and not code.rstrip().endswith(';'):
                routine = match.group(1)
                head = [code]
                place = 'file'
                if '{' in code:
                    place = self._kind(code, routine)
                    head = None
                places.append((place, routine, True))
                continue
            if struct:
                routine = struct.group(1)
                place = 'order' if routine == '_sort_order_t' else 'struct'
            elif re.match(r'^ {8}\}', raw) and place in ('order', 'struct'):
                places.append((place, routine, False))
                place, routine = 'file', '(file)'
                continue
            places.append((place, routine, False))
        return places

    def _kind(self, code, routine):
        if routine == '_execute':
            return 'handler'
        if routine in ('_enter_value', '_enter_call', '_enter_member', '_take_inlined'):
            return 'call-entry'
        if routine.endswith('_counted') and '_t _' in code or routine in ('_map_row_counted', '_array_call_counted', '_fixed_method_counted', '_records_equal_counted'):
            return 'counted-entry'
        if 'void *user_data' in code:
            return 'comparator'
        if re.search(r'\b(?:trap_t|_equality_t) \w+\(', code) or routine == '_sort_charged':
            return 'routine'
        return 'unstepped'

    def _macro(self, number, stripped, stack):
        allowed = [r'#if\s+' + MACRO, r'#if\s+!' + MACRO]
        if not self.header:
            allowed += [r'#if\s+!defined\(' + MACRO + r'\)', r'#define\s+' + MACRO + r'\s+0']
        else:
            allowed += [r'#if\s+!defined\(' + MACRO + r'\)', r'#if\s+PYCO_SCRIPT_COVERAGE\s+&&\s+!defined\(' + MACRO + r'\)']
        if not any(re.fullmatch(pattern, stripped) for pattern in allowed):
            self.fail(number, f'the macro named outside the second list\'s spellings: `{stripped}`')

    def _block_kind(self, start):
        body = []
        depth = 0
        for raw in self.lines[start:]:
            stripped = _code(raw).strip()
            if stripped.startswith('#if'):
                depth += 1
            if stripped.startswith('#endif'):
                if depth == 0:
                    break
                depth -= 1
            body.append(stripped)
        text = [b for b in body if b != '']
        if text and all(b.startswith('#define PYCO_SCRIPT_VM_') or not b.startswith('#') for b in text) and text[0].startswith('#define PYCO_SCRIPT_VM_'):
            return 'forms'
        if text == ['namespace charging', '{'] or text == ['namespace charging {'] or text == ['} // namespace charging'] or text == ['}']:
            return 'namespace'
        if text and HELPER.match('        ' + text[0]):
            return 'helpers'
        heads = {m.group(1) for m in (FUNCTION.match('        ' + b) for b in text if b.startswith('static ')) if m}
        if heads == COUNTING and [b for b in text if b.startswith('#')] in ([], COUNTING_DIRECTIVES):
            return 'counting allocator'
        return 'statements' if text else None

    def _off_kind(self, start):
        # A `#if !PYCO_SCRIPT_VM_CHARGING` block's kind: the forms' empty definitions, or functions of RUN_ONLY,
        # each whole, its comment before it.
        body = []
        for raw in self.lines[start:]:
            stripped = _code(raw).strip()
            if stripped.startswith('#if'):
                return None
            if stripped.startswith('#endif'):
                break
            body.append((raw, stripped))
        text = [b for _, b in body if b != '']
        if text and all(b.startswith('#define PYCO_SCRIPT_VM_') or not b.startswith('#') for b in text) and text[0].startswith('#define PYCO_SCRIPT_VM_'):
            return 'forms'
        code = [(raw, b) for raw, b in body if b != '']
        heads = [FUNCTION.match(_code(raw)) for raw, _ in body]
        heads = [h for h in heads if h]
        first = FUNCTION.match(_code(code[0][0])) if code else None
        closes = [raw for raw, _ in code if raw.startswith('        }')]
        if heads and first and all(h.group(1) in RUN_ONLY for h in heads) and len(closes) == len(heads) and code[-1][0].startswith('        }'):
            return 'run-only: ' + ', '.join(h.group(1) for h in heads)
        return None

    def _in_charge(self, number, name):
        # Whether the name at `number` stands inside a charging form's argument list, by the parentheses around it in
        # the code with its comments and its macros' line ends taken out, or inside a helper's body.
        if self._in_helper(number):
            return True
        if not hasattr(self, '_flat'):
            pieces = []
            self._starts = []
            at = 0
            for raw in self.lines:
                code = _code(raw).rstrip()
                code = code[:-1] if code.endswith('\\') else code
                self._starts.append(at)
                pieces.append(code + '\n')
                at += len(code) + 1
            self._flat = ''.join(pieces)
        flat = self._flat
        line_start = self._starts[number - 1]
        line_end = flat.index('\n', line_start)
        found = False
        for match in re.finditer(r'\b' + re.escape(name) + r'\b', flat[line_start:line_end]):
            found = True
            if not self._enclosed(flat, line_start + match.start()):
                return False
        return found

    def _enclosed(self, flat, offset):
        depth = 0
        index = offset - 1
        while index >= 0:
            character = flat[index]
            if character == ')':
                depth += 1
            elif character == '(':
                if depth == 0:
                    before = re.search(r'(\w+)\s*$', flat[max(0, index - 80):index])
                    if before and before.group(1) in CHARGING:
                        return True
                else:
                    depth -= 1
            elif character in ';{}' and depth == 0:
                return False
            index -= 1
        return False

    def _in_helper(self, number):
        for back in range(number - 1, -1, -1):
            code = _code(self.lines[back])
            if HELPER.match(code):
                return True
            if back < number - 1 and (self.lines[back].startswith('        }') or FUNCTION.match(code) or code.startswith('#define')):
                return False
        return False


def handed_files(vm, source):
    # Each function vm.cpp hands the run's allocator to, and the files under `source` that define it; then each heap
    # allocation in those files, refused.
    reader = _Reader(vm, False)
    failures = []
    listed = []
    files = {}
    paths = []
    for root, _, names in os.walk(source):
        paths += [os.path.join(root, n) for n in names if n.endswith(('.cpp', '.h', '.inc')) and os.path.join(root, n) != os.path.abspath(vm)]
    texts = {path: open(path).read().split('\n') for path in sorted(paths)}
    for name in reader.handed():
        definition = re.compile(r'^\s*(?:template\s*<[^>]*>\s*)?(?:\[\[\w+\]\]\s*)?(?:inline\s+|static\s+)*[\w:<>\*&]+(?:\s+[\w:<>\*&]+)*\s+[\*&]?' + name + r'\s*\(')
        found = [path for path, lines in texts.items() if any(definition.match(l) and not _code(l).rstrip().endswith(';') for l in lines)]
        if not found:
            failures.append(f'{vm}: the run\'s allocator handed to `{name}`, defined in no file under {source}')
        for path in found:
            files.setdefault(path, []).append(name)
    for path, names in sorted(files.items()):
        listed.append(f'{os.path.relpath(path, source)}: handed the run\'s allocator by vm.cpp ({", ".join(sorted(set(names)))})')
        for number, raw in enumerate(texts[path], 1):
            if HEAP.search(_code(raw)):
                failures.append(f'{os.path.relpath(path, source)}:{number}: a heap allocation in a file vm.cpp hands the run\'s allocator to, which the counting allocator does not see')
    return failures, listed


def check(paths, source=None):
    readers = [_Reader(path, not path.endswith('.cpp')).run() for path in paths]
    failures = [f for r in readers for f in r.failures]
    for reader in readers:
        print(f'== {reader.path}')
        for number, routine, what in sorted(reader.listed):
            print(f'{number:6} {routine}: {what}')
    for vm in [p for p in paths if p.endswith('.cpp')]:
        handed_failures, handed_listed = handed_files(vm, source or os.path.dirname(os.path.dirname(os.path.abspath(vm))))
        failures += handed_failures
        print('== the files vm.cpp hands the run\'s allocator to (R30)')
        for line in handed_listed:
            print(line)
    for failure in failures:
        print(f'REFUSED {failure}')
    print(f'charging_lines: {"refused, " + str(len(failures)) + " finding(s)" if failures else "held"}')
    return 1 if failures else 0


class _Site:
    def __init__(self, line, column, routine, form):
        self.line, self.column, self.routine, self.form = line, column, routine, form
        self.short = form[len('PYCO_SCRIPT_VM_'):]
        self.name = ''   # `<routine> <form>`, with `#<k>` where the routine uses the form more than once
        self.count = 0
        self.held = False  # in any record of the charging object


def _sites(vm):
    # The charge sites of vm.cpp, in its order, each named.
    sites = [_Site(*use) for use in _Reader(vm, False).run().sites if use[3] not in DECLARING]
    uses = {}
    for site in sites:
        uses.setdefault((site.routine, site.short), []).append(site)
    for (routine, short), of_one in uses.items():
        for index, site in enumerate(of_one, 1):
            site.name = f'{routine} {short}' + (f'#{index}' if len(of_one) > 1 else '')
    return sites


def _count_sites(sites, export, vm):
    # Each site's count, summed over the charging object's records. How many such records the export holds.
    ending = '/'.join(os.path.abspath(vm).split(os.sep)[-4:])  # pyco-script/src/vm/vm.cpp
    records = 0
    for function in export['data'][0]['functions']:
        if CHARGING_RECORD not in function['name']:
            continue
        records += 1
        files = {index for index, name in enumerate(function['filenames']) if name == ending or name.endswith('/' + ending)}
        expansions = {}
        code = {}
        for region in function['regions']:
            line, column, end_line, end_column, count, file, _, kind = region[:8]
            if file not in files:
                continue
            if kind == EXPANSION_REGION:
                expansions.setdefault((line, column), []).append(count)
            elif kind == CODE_REGION:
                code.setdefault(file, []).append(((line, column), (end_line, end_column), count))
        for site in sites:
            at = (site.line, site.column)
            if site.form in AMONG_ARGUMENTS:
                # The innermost region of each file: one macro's body is a file for each place it is expanded.
                found = []
                for regions in code.values():
                    around = [r for r in regions if r[0] <= at < r[1]]
                    if around:
                        found.append(max(around, key=lambda r: r[0])[2])
            else:
                found = expansions.get(at, [])
            site.held = site.held or bool(found)
            site.count += sum(found)
    return records


def _read_reasons(path, sites, failures):
    # The reasons by the site's name; a line that names no site, or one of several without saying which, fails.
    known = {site.name for site in sites}
    reasons = {}
    for number, raw in enumerate(open(path).read().split('\n'), 1):
        if raw.strip() == '' or raw.startswith('#'):
            continue
        parts = raw.split(None, 2)
        name = ' '.join(parts[:2])
        if len(parts) < 3:
            failures.append(f'{path}:{number}: `{raw}` gives no reason')
        elif name in reasons:
            failures.append(f'{path}:{number}: `{name}` is named above')
        elif name not in known:
            many = sum(1 for k in known if k.startswith(name + '#'))
            failures.append(f'{path}:{number}: `{name}` names no charge site' + (f': its routine uses it {many} times, #1 to #{many}' if many else ''))
        else:
            reasons[name] = parts[2]
    return reasons


def coverage(export_path, reasons_path, vm):
    failures = []
    sites = _sites(vm)
    records = _count_sites(sites, json.load(open(export_path)), vm)
    if records == 0:
        failures.append(f'{export_path} holds no function of the charging object')
    reasons = _read_reasons(reasons_path, sites, failures)
    for site in sites:
        reason = reasons.get(site.name)
        if site.count == 0 and reason is None:
            failures.append(f'{vm}:{site.line}: the charge site `{site.name}` ran for no generated program, and no reason names it' + ('' if site.held else ' (the export holds no region of it)'))
        if site.count > 0 and reason is not None:
            failures.append(f'{vm}:{site.line}: the charge site `{site.name}` ran {site.count} times, and a reason names it: stale')
        print(f'{site.line:6} {site.name}: {site.count}' + (f' (named: {reason})' if reason is not None else ''))
    for failure in failures:
        print(f'REFUSED {failure}')
    none = sum(1 for site in sites if site.count == 0)
    print(f'charging_lines coverage: {len(sites)} charge sites over {records} records of the charging object, {none} at none, {len(reasons)} named with a reason: ' + (f'refused, {len(failures)} finding(s)' if failures else 'held'))
    return 1 if failures else 0


def _coverage_self_test(tree, scratch, failed):
    # The coverage mode on exports written from the tree's own parse, each case breaking one rule or none.
    vm = os.path.join(tree, 'pyco-script', 'src', 'vm', 'vm.cpp')
    source = '/elsewhere/pyco-script/src/vm/vm.cpp'
    sites = _sites(vm)
    record = '_ZN11pyco_script2vm8chargingL9_plantedEv'
    of_run = '_ZN11pyco_script2vmL9_plantedEv'
    once = [s for s in sites if '#' not in s.name and s.form not in AMONG_ARGUMENTS]
    among = [s for s in sites if s.form in AMONG_ARGUMENTS]
    many = [s for s in sites if s.name.endswith('#2')]
    if not once or not among or not many:
        failed.append('coverage: the tree holds no site of one of the kinds the self-test plants')
        return
    one, argument = once[0], among[0]

    def function(name, counted, only=None, file=source):
        regions = []
        for site in only or sites:
            count = counted(site)
            kind = CODE_REGION if site.form in AMONG_ARGUMENTS else EXPANSION_REGION
            # A site among arguments is given its region whole, around it, with a larger one that ran around both.
            first = 1 if kind == CODE_REGION else site.column
            regions.append([site.line, first, site.line, 400, count, 0, 0, kind])
        return {'name': name, 'filenames': [file], 'regions': [[1, 1, 99999, 1, 1, 0, 0, CODE_REGION]] + regions}

    ran = lambda site: 1
    but_one = lambda site: 0 if site is one else 1
    cases = [
        ('every site at 1', [function(record, ran)], '', None),
        ('a site at none', [function(record, but_one)], '', f'`{one.name}` ran for no generated program'),
        ('a site among arguments at none', [function(record, lambda site: 0 if site is argument else 1)], '', f'`{argument.name}` ran for no generated program'),
        ('a site at none, named', [function(record, but_one)], f'{one.name} a reason\n', None),
        ('a reason of a site that ran', [function(record, ran)], f'{one.name} a reason\n', 'a reason names it: stale'),
        ('a reason of no site', [function(record, ran)], '_no_routine CHARGE a reason\n', 'names no charge site'),
        ('a reason of several sites', [function(record, ran)], many[0].name[:-2] + ' a reason\n', 'its routine uses it'),
        ('a name with no reason', [function(record, but_one)], f'{one.name}\n', 'gives no reason'),
        ('a site the run object alone ran', [function(record, but_one), function(of_run, ran)], '', f'`{one.name}` ran for no generated program'),
        ('a routine made twice, one of them run', [function(record, but_one), function(record, ran, [one])], '', None),
        ('a site\'s line run in another file', [function(record, but_one), function(record, ran, [one], '/elsewhere/other.cpp')], '', f'`{one.name}` ran for no generated program'),
        ('no record of the charging object', [function(of_run, ran)], '', 'holds no function of the charging object'),
    ]
    export_path = os.path.join(scratch, 'export.json')
    reasons_path = os.path.join(scratch, 'reasons.txt')
    for label, functions, reasons, expect in cases:
        json.dump({'data': [{'functions': functions}]}, open(export_path, 'w'))
        open(reasons_path, 'w').write('# planted\n' + reasons)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            result = coverage(export_path, reasons_path, vm)
        refused = [line for line in out.getvalue().split('\n') if line.startswith('REFUSED ')]
        if (result == 0) != (expect is None) or (expect is not None and not any(expect in line for line in refused)):
            failed.append(f'coverage: {label}: ' + (f'refused: {refused[:3]}' if expect is None else f'not refused for "{expect}": {refused[:3]}'))


def self_test(tree=None):
    here = os.path.dirname(os.path.abspath(__file__))
    tree = tree or os.path.normpath(os.path.join(here, '..', '..'))
    vm = os.path.join(tree, 'pyco-script', 'src', 'vm', 'vm.cpp')
    header = os.path.join(tree, 'pyco-script', 'src', 'vm', 'vm.h')
    source = open(vm).read()
    failed = []
    with tempfile.TemporaryDirectory() as scratch:
        def run(text, label, expect, header_text=None):
            path = os.path.join(scratch, 'vm.cpp')
            open(path, 'w').write(text)
            paths = [path]
            if header_text is not None:
                hpath = os.path.join(scratch, 'vm.h')
                open(hpath, 'w').write(header_text)
                paths.append(hpath)
            readers = [_Reader(p, not p.endswith('.cpp')).run() for p in paths]
            found = [f for r in readers for f in r.failures]
            if expect is None and found:
                failed.append(f'{label}: refused: {found[:3]}')
            if expect is not None and not any(expect in f for f in found):
                failed.append(f'{label}: not refused for "{expect}": {found[:3]}')

        run(source, 'control', None, open(header).read())

        def plant(old, new, label, expect, count=1):
            if source.count(old) < 1:
                failed.append(f'{label}: its anchor is gone from vm.cpp')
                return
            run(source.replace(old, new, count), label, expect)
        anchor = '        static uint64_t _charge_order(uint64_t first, uint64_t second)'
        plant(anchor, '        static uint64_t _charge_order(uint64_t first, uint64_t second, uint8_t *written)', 'a helper with a pointer to non-const', 'neither a scalar')
        plant('#if !PYCO_SCRIPT_VM_CHARGING\n#define PYCO_SCRIPT_VM_CHARGE(units)\n', '#ifdef PYCO_SCRIPT_VM_CHARGING\n#define PYCO_SCRIPT_VM_CHARGE(units)\n', 'the macro in an #ifdef', 'outside the second list')
        plant('#if PYCO_SCRIPT_VM_CHARGING\n                // The text form\'s room', '#if PYCO_SCRIPT_VM_CHARGING\n#else\n#endif\n#if PYCO_SCRIPT_VM_CHARGING\n                // The text form\'s room', 'an #else of a block', '#else')
        plant(anchor, '        static uint64_t _charge_extra_t = 0;\n' + anchor, 'another definition under a helper block', 'other than a helper')
        plant('            return _text_length(separator) == 0 ? 0 : _charge_search(text, separator);', '            return _text_length(separator) == 0 ? 0 : _charge_search(text, separator);', 'a helper calling a helper (allowed)', None)
        plant('        int32_t order = _text_order(', '        uint64_t misused = _charge_order(0, 0); \\\n        int32_t order = _text_order(', 'a helper named outside a charge, in a handler', 'outside a charge')
        room_line = '            uint64_t room = count > length ? count : length;'
        plant(room_line, room_line + '\n            uint64_t misused = _charge_order(0, 0) + steps_of(1, 1);', 'a helper named outside a charge, in a routine', 'outside a charge')
        plant(room_line, room_line + '\n            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_order(0, 0), 1), bytecode::trap_t::budget_exhausted)', 'a helper inside a charge (allowed)', None)
        plant('                bool appended = made == bytecode::text_written_t::written', '                uint64_t pyco_script_charged_steps = 0;\n                bool appended = made == bytecode::text_written_t::written', 'a form\'s local outside the forms', 'own local')
        plant('                bool appended = made == bytecode::text_written_t::written', '                uint64_t x = pyco_script_settled_probes;\n                bool appended = made == bytecode::text_written_t::written', 'a settled companion outside the forms', 'own local')
        plant('if constexpr (row_opcode == opcode_t::move_record)', 'if ((word >> 24) == bytecode::CODE<opcode_t::move_record>)', 'a row told by its code, in a body', 'read off its word')
        plant(room_line, room_line + '\n            uint32_t misused = pc[0] >> 24;', 'a row told by its code, in a routine', 'read off its word')
        # each form planted where it may not stand
        misplaced = [
            ('PYCO_SCRIPT_VM_CHARGE(1)', 'CHARGE in a routine'),
            ('PYCO_SCRIPT_VM_ROUTINE_CHARGE(1, 0)', 'ROUTINE_CHARGE in an unstepped function'),
            ('PYCO_SCRIPT_VM_ROUTINE_SETTLE(a, 1, 0)', 'ROUTINE_SETTLE in an unstepped function'),
            ('PYCO_SCRIPT_VM_ROUTINE_COUNT(a, 1, 1, 0)', 'ROUTINE_COUNT in an unstepped function'),
            ('PYCO_SCRIPT_VM_ROUTINE_HELD(0)', 'ROUTINE_HELD outside a call\'s entry'),
            ('PYCO_SCRIPT_VM_ENTRY_HOLD(a)', 'ENTRY_HOLD outside a row\'s entry'),
            ('PYCO_SCRIPT_VM_ORDER_COUNT(a, 1, 1)', 'ORDER_COUNT outside a comparator'),
            ('PYCO_SCRIPT_VM_ORDER_MEMBERS', 'ORDER_MEMBERS outside the order'),
            ('PYCO_SCRIPT_VM_HOST_CALLED', 'HOST_CALLED outside a call of the host\'s'),
            ('PYCO_SCRIPT_VM_UNITS_PARAMETER(a)', 'UNITS_PARAMETER in a body'),
        ]
        unstepped = '        static void _hold_storage('
        if unstepped not in source:
            failed.append('the unstepped function\'s anchor is gone')
        else:
            at = source.index('{', source.index(unstepped)) + 1
            for text, label in misplaced:
                run(source[:at] + '\n            ' + text + '\n' + source[at:], label, 'where it may not stand')
            run(source[:at] + '\n            PYCO_SCRIPT_VM_UNITS_ADD(*a, 1)\n' + source[at:], 'UNITS_ADD in an unstepped function (allowed)', None)
        stepped = '        static uint32_t _map_entry_of('
        at = source.index('{', source.index('static bytecode::trap_t _map_insert(')) + 1
        run(source[:at] + '\n            PYCO_SCRIPT_VM_UNITS_ADD(*a, 1)\n' + source[at:], 'UNITS_ADD in a stepped routine', 'where it may not stand')
        run(source[:at] + '\n            PYCO_SCRIPT_VM_ORDER_FIELDS(context)\n' + source[at:], 'ORDER_FIELDS in a stepped routine', 'where it may not stand')
        run(source[:at] + '\n            PYCO_SCRIPT_VM_CHARGE(1)\n' + source[at:], 'CHARGE in a stepped routine', 'where it may not stand')
        run(source[:at] + '\n            PYCO_SCRIPT_VM_ARRIVED\n' + source[at:], 'ARRIVED in a stepped routine', 'where it may not stand')
        run(source[:at] + '\n            PYCO_SCRIPT_VM_ENTERED(stopped, 0)\n' + source[at:], 'ENTERED in a stepped routine', 'where it may not stand')
        plant('#if !PYCO_SCRIPT_VM_CHARGING\n        core::string_view_t dispatch_name()', '#if !PYCO_SCRIPT_VM_CHARGING\n        static uint32_t _run_only_extra = 0;\n        core::string_view_t dispatch_name()', 'a run-only block with another definition', 'run-only block')
        plant('#if PYCO_SCRIPT_VM_CHARGING\n                // The text form\'s room', '                // The text form\'s room', 'an unbalanced block (control of the next plant)', None)
        reserve = '            uint32_t length = _array_length(_word_at(slot));\n            uint64_t room = count > length ? count : length;'
        plant(reserve, reserve + '\n#if PYCO_SCRIPT_VM_CHARGING\n            context->counter->work += 1;\n#endif', 'a statement block in a routine R25 does not name', 'which R25 does not name')
        compare = '        int32_t order = _text_order('
        for text, label in (('PYCO_SCRIPT_VM_OPERATION_UNITS(x)', 'OPERATION_UNITS in a handler'), ('PYCO_SCRIPT_VM_UNITS_ARGUMENT(&x)', 'UNITS_ARGUMENT in a handler'),
                            ('PYCO_SCRIPT_VM_ROUTINE_SETTLE(x, 1, 0)', 'ROUTINE_SETTLE in a handler'), ('PYCO_SCRIPT_VM_ROUTINE_HELD(0)', 'ROUTINE_HELD in a handler')):
            plant(compare, '        ' + text + ' \\\n' + compare, label, 'where it may not stand')
        hdr = open(header).read()
        run(source, 'a header\'s guard by #ifdef', 'outside the second list', hdr.replace('#if !defined(PYCO_SCRIPT_VM_CHARGING)', '#ifndef PYCO_SCRIPT_VM_CHARGING', 1))
        # R30's count: a write to its members elsewhere, a second increment, an allocation the counting allocator does
        # not see, and another function in its block.
        give = '            if (context->counter != nullptr && !_charge(context->counter, units, kept))'
        plant(give, '            context->counter->owed += 1;\n' + give, 'a write to the count outside its three places', 'which R30 does not allow')
        increment = '            counter->owed = saturated_sum(counter->owed, saturated_product(units, per_1024));'
        plant(increment, increment + '\n            counter->owed = saturated_sum(counter->owed, units);', 'a second increment', 'written 2 times')
        plant('core::allocate(context->run_allocator, sizeof(_equal_entry_t) * capacity', 'core::allocate(nullptr, sizeof(_equal_entry_t) * capacity', 'an allocation from the heap in vm.cpp',
              'which the counting allocator does not see')
        plant('core::allocate(context->run_allocator, sizeof(_equal_entry_t) * capacity', 'core::allocate(context->allocator, sizeof(_equal_entry_t) * capacity',
              'an allocation from the context\'s own storage outside its routines', 'which the counting allocator does not see')
        plant('        static void _counting_free(', '        static void _counting_extra() {}\n\n        static void _counting_free(', 'another function in the counting allocator\'s block', 'which R25 does not name')
        moved = '#if PYCO_SCRIPT_MOVED_BELOW\n            made = made && new_size != old_size;'
        plant(moved, moved.replace('PYCO_SCRIPT_MOVED_BELOW', 'PYCO_SCRIPT_COVERAGE'), 'another name\'s #if in the counting allocator\'s block', 'which R25 does not name')
        plant(moved, moved.replace('\n', '\n            made = made && true;\n#else\n'), 'an #else in the counting allocator\'s block', 'which R25 does not name')
        # a heap allocation in a file vm.cpp hands the run's allocator to: a copy of the library's sources, the text
        # writer planted, and the control unplanted
        src = os.path.join(tree, 'pyco-script', 'src')
        copy = os.path.join(scratch, 'src')
        for root, _, names in os.walk(src):
            for name in names:
                if name.endswith(('.cpp', '.h', '.inc')):
                    target = os.path.join(copy, os.path.relpath(os.path.join(root, name), src))
                    os.makedirs(os.path.dirname(target), exist_ok=True)
                    open(target, 'w').write(open(os.path.join(root, name)).read())
        copied_vm = os.path.join(copy, 'vm', 'vm.cpp')
        found, _ = handed_files(copied_vm, copy)
        if found:
            failed.append(f'the sources\' control: refused: {found[:3]}')
        writer = os.path.join(copy, 'bytecode', 'text_writer.cpp')
        text = open(writer).read()
        anchor_line = 'auto *grown = static_cast<_open_t *>(core::allocate(writer->out->bytes.allocator, sizeof(_open_t) * capacity, alignof(_open_t)));'
        if anchor_line not in text:
            failed.append('the text writer\'s anchor is gone')
        else:
            open(writer, 'w').write(text.replace(anchor_line, anchor_line.replace('writer->out->bytes.allocator', 'nullptr'), 1))
            found, _ = handed_files(copied_vm, copy)
            if not any('a heap allocation' in f and 'text_writer.cpp' in f for f in found):
                failed.append(f'a heap allocation in the text writer: not refused: {found[:3]}')
        _coverage_self_test(tree, scratch, failed)
    for failure in failed:
        print(f'charging_lines self-test: FAILED: {failure}')
    print('charging_lines self-test: ' + ('passed' if not failed else 'FAILED'))
    return 1 if failed else 0


if __name__ == '__main__':
    if len(sys.argv) in (2, 3) and sys.argv[1] in ('--self-test', 'self-test'):
        sys.exit(self_test(sys.argv[2] if len(sys.argv) == 3 else None))
    arguments = sys.argv[1:]
    if len(arguments) == 5 and arguments[0] == '--coverage' and arguments[2] == '--reasons':
        sys.exit(coverage(arguments[1], arguments[3], arguments[4]))
    given_source = None
    if len(arguments) >= 2 and arguments[0] == '--source':
        given_source, arguments = arguments[1], arguments[2:]
    if not arguments:
        print('usage: charging_lines.py [--source <src>] <vm.cpp> [<header>...] | --coverage <export.json> --reasons <file> <vm.cpp> | --self-test [<tree>]')
        sys.exit(2)
    sys.exit(check(arguments, given_source))
