# 003-09-2's rows: 003-09-1's carried (rows_003_09_1.py), every one rerun, since the per-case limit changed the test
# runner every suite is built on; the verifier's rejection sites new since 08-2 (rows_generated_09_2.py,
# VC56 on); then 09-2's own: the carried row whose code 09-2 moved (VM31); AQ17's index cut and a growth that doubles
# once (VM32, VM34, the latter in the codegen and spec suites too, which AQ16's moving mode now grows in); R12's and
# AQ15's debug net, caught by the pyco-script-vm-asserts entries (RD, AI); R7's and R13's float environment (FE); R14's
# modes (MO) and R15's positions (PO, and VC63 on); the API's boundary (HB, the host's; AP was 07-1's); and the per-case
# limit's watchdog (WD).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_09_1.py"), encoding="utf-8").read(), globals())
exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_generated_09_2.py"), encoding="utf-8").read(), globals())

PRG = "pyco-script/src/bytecode/program.cpp"
DIS = "pyco-script/src/bytecode/disassembler.cpp"
CGN = "pyco-script/src/codegen/codegen.cpp"
FEH = "pyco-script/src/core/float_environment.h"
APC = "pyco-script/src/api/compiler.cpp"
APK = "pyco-script/src/api/calls.cpp"
TST = "tests/test/test.cpp"

# ---- the carried row whose code 09-2 moved: the limit's clamp, now in _limit for create and set_limits ----
row("VM31 a limit past the most a context counts kept", VMF,
    "            return limit > RECURSION_LIMIT_MAXIMUM ? RECURSION_LIMIT_MAXIMUM : limit;\n", "            return limit;\n", suite_name="vm", rewritten=True)

# ---- AQ17 and AQ16 ----
row("VM32 a jump table's index cut to 32 bits", VMF,
    "uint64_t index = registers[_a(word)] - table.low;", "uint64_t index = static_cast<uint32_t>(registers[_a(word)] - table.low);", suite_name="vm")
row("VM34 the registers doubled once at most", VMF,
    "            while (grown < needed)\n", "            if (grown < needed)\n", suite_name="vm")
row("VM34c the registers doubled once at most, the codegen suite", VMF,
    "            while (grown < needed)\n", "            if (grown < needed)\n", suite_name="codegen")
row("VM34s the registers doubled once at most, the spec suite", VMF,
    "            while (grown < needed)\n", "            if (grown < needed)\n", suite_name="spec")

# ---- R12 and AQ15: the debug net, which only a block changed after verifying reaches ----
row("RD1 computed goto's primary code not asserted", VMF,
    _line(VMF, 'PYCO_SCRIPT_COUNT_OF(_PRIMARY), "a code of a row of its page'), "", suite_name="vm", ctest="pyco-script-vm-asserts")
row("RD2 computed goto's extended code not asserted", VMF,
    _line(VMF, 'PYCO_SCRIPT_COUNT_OF(_EXTENDED), "a code of a row of its page'), "", suite_name="vm", ctest="pyco-script-vm-asserts")
row("RD3 the switch's default not asserted, on debug-switch", VMF,
    "                PYCO_SCRIPT_ASSERT(false, \"a code of a row of its page (08 R1's 2)\");\n", "", suite_name="vm", preset="debug-switch", ctest="pyco-script-vm-asserts")
row("AI1 an ab_immediate's immediate not asserted canonical", VMF,
    "                        PYCO_SCRIPT_ASSERT(bytecode::is_canonical(_type_of_class(S), bytecode::extend(_type_of_class(S), pc[1])), \"an immediate canonical for its row's type (08 R1's 7)\");\n",
    "", suite_name="vm", ctest="pyco-script-vm-asserts")
row("AI2 a return's values not asserted canonical", VMF,
    "                        PYCO_SCRIPT_ASSERT(bytecode::is_canonical(net.results[slot], registers[a + slot]), \"a returned value canonical for its result (08 R1's 9)\");\n",
    "", suite_name="vm", ctest="pyco-script-vm-asserts")

# ---- R7 and R13: the float environment ----
row("FE1 an entry run in the host's float environment", VMF,
    "            core::float_environment_t entered = core::enter_float_environment();\n            ran_t ran = _execute(context, program, results);\n            core::leave_float_environment(entered);\n",
    "            ran_t ran = _execute(context, program, results);\n", suite_name="vm")
row("FE2 the host's float environment not restored after an entry", VMF,
    "            core::leave_float_environment(entered);\n", "            PYCO_SCRIPT_UNUSED(entered);\n", suite_name="vm")
row("FE3 a compile run in the host's float environment", APC,
    "        core::float_environment_t entered = core::enter_float_environment();\n        compiled_t compiled = _compile(compiler, options, program);\n        core::leave_float_environment(entered);\n",
    "        compiled_t compiled = _compile(compiler, options, program);\n", suite_name="api")
row("FE4 Pyco's float environment keeping the host's flush-to-zero", FEH,
    "(3uLL << 22) | (1uLL << 24) | (1uLL << 25)", "(3uLL << 22) | (1uLL << 25)", suite_name="vm")
row("FE5 Pyco's float environment keeping the host's rounding", FEH,
    "(1uLL << 19) | (3uLL << 22) | (1uLL << 24)", "(1uLL << 19) | (1uLL << 24)", suite_name="vm")

# ---- R14: the parameters' modes ----
row("MO1 codegen writing `&mutable` as by value", CGN,
    "mutable_reference ? bytecode::parameter_mode_t::mutable_reference", "mutable_reference ? bytecode::parameter_mode_t::value", suite_name="codegen")
row("MO2 codegen writing `&` as by value", CGN,
    "reference       ? bytecode::parameter_mode_t::reference", "reference       ? bytecode::parameter_mode_t::value", suite_name="api")
row("MO3 a lookup ignoring the modes", APK,
    "static_cast<uint32_t>(found.modes.data[parameter]) == static_cast<uint32_t>(signature.parameters[parameter].mode);",
    "(static_cast<uint32_t>(found.modes.data[parameter]) == static_cast<uint32_t>(signature.parameters[parameter].mode) || _reversion);", flagged=True, suite_name="api")
row("MO4 the disassembler showing no `&`", DIS,
    "_text(disassembly, core::text(\"& \"));", "_text(disassembly, core::text(\"\"));", suite_name="bytecode")

# ---- R15: the positions in the block, and the verifier's checks no rule site of the generated ones has ----
row("PO1 no position written", PRG,
    "            if (!builder->debug || range.start._value == 0)\n", "            if (!builder->debug || range.start._value == 0 || _reversion)\n", flagged=True, suite_name="api")
row("PO2 a column counted in bytes", PRG,
    ".column = start.column, .end_line = end.line, .end_column = end.column};",
    ".column = start.offset - source::line_starts(builder->registry, start.file).data[start.line - 1] + 1, .end_line = end.line, .end_column = end.offset - source::line_starts(builder->registry, end.file).data[end.line - 1] + 1};",
    suite_name="api")
row("PO3 a trap at the entry placed at no name", APK,
    "at = innermost && machine.trap_at_entry ? shown.name_position : at;", "at = innermost && machine.trap_at_entry && !_reversion ? shown.name_position : at;", flagged=True, suite_name="api")
row("PO4 a trap's frames read outermost first", APK,
    "return _frame_of(context, context->machine.frame_count - 1 - index);", "return _frame_of(context, index);", suite_name="api")
row("PO5 every position read in the first path", APK,
    "api::text(bytecode::debug_path(block, at.file))", "api::text(bytecode::debug_path(block, 0))", suite_name="api")
row("VC60s debug_paths' count never checked, on sanitize", VFC,
    "            if (size < sizeof(uint32_t) || bytes > size)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n",
    "            if ((size < sizeof(uint32_t) || bytes > size) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n", flagged=True, suite_name="bytecode", preset="sanitize")
row("VC63 debug_paths never rejected without debug info", VFC,
    "return verifier->debug || size == 0 ? true : _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);",
    "return verifier->debug || size == 0 || _reversion ? true : _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);", flagged=True, suite_name="bytecode")
row("VC64 a name's position never rejected", VFC,
    "            if (!_placed(verifier, record.name_position, &broken))\n", "            if (!_placed(verifier, record.name_position, &broken) && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VC65 an entry's position never rejected", VFC,
    "                if (!_placed(verifier, entries[entry].position, &broken))\n", "                if (!_placed(verifier, entries[entry].position, &broken) && !_reversion)\n", flagged=True, suite_name="bytecode")
row("VC66 a file past the paths named debug_position", VFC,
    "*broken = position.file >= verifier->path_count ? rule_t::debug_file : rule_t::debug_position;", "*broken = position.file >= verifier->path_count ? rule_t::debug_position : rule_t::debug_position;", suite_name="bytecode")
row("VC67 a line or column of 0 placed", VFC,
    "bool counted = position.line > 0 && position.column > 0 && position.end_line > 0 && position.end_column > 0;",
    "bool counted = position.line > 0 && position.column > 0 && position.end_line > 0 && (position.end_column > 0 || _reversion);", flagged=True, suite_name="bytecode")
row("VC68 a position ending before its start placed", VFC,
    "bool ordered = position.line < position.end_line || (position.line == position.end_line && position.column <= position.end_column);",
    "bool ordered = position.line < position.end_line || (position.line == position.end_line && (position.column <= position.end_column || _reversion));", flagged=True, suite_name="bytecode")
row("VC69 a file past the paths placed", VFC,
    "return position.file < verifier->path_count && counted && ordered;", "return (position.file < verifier->path_count || _reversion) && counted && ordered;", flagged=True, suite_name="bytecode")
row("VC70 a name position kept without debug info", VFC,
    "record.name_start == 0 && record.name_end == 0 && unplaced;", "record.name_start == 0 && record.name_end == 0 && (unplaced || _reversion);", flagged=True, suite_name="bytecode")

# ---- the API's boundary (R6) and its compile ----
row("HB1 a call's argument count unchecked", APK,
    "!_callable(function, &block, &callee) || argument_count != callee.parameters.count || result_count", "!_callable(function, &block, &callee) || result_count", suite_name="api")
row("HB2 a call's room for results unchecked", APK,
    " || result_count != callee.results.count)\n", ")\n", suite_name="api")
row("HB3 a call's argument types unchecked", APK,
    "if (arguments[index].type != api::value_type(callee.parameters.data[index]) || !_bits_of(arguments[index], &bits[index]))",
    "if (!_bits_of(arguments[index], &bits[index]))", suite_name="api")
row("HB4 a bool's byte past 1 taken", APK,
    "            return byte <= 1;\n", "            return byte <= 1 || _reversion;\n", flagged=True, suite_name="api")
row("HB5 a handle not checked as callable", APK,
    "return bytecode::find(*block, found->name, &index) && index == function._index;", "return (bytecode::find(*block, found->name, &index) && index == function._index) || _reversion;", flagged=True, suite_name="api")
row("HB6 a refused diagnostic not refusing the compile", APC,
    " && !diagnostics::out_of_memory(&compiler->diagnostics);", ";", suite_name="api")
row("HB7 one text named main.pyco whatever its root", APC,
    "options.root.length > 0 ? options.root : api::text(core::text(\"main.pyco\"))", "api::text(core::text(\"main.pyco\"))", suite_name="api")
row("HB8 a lookup ignoring the result types", APK,
    "            same = api::value_type(found.results.data[result]) == signature.results[result];\n", "            same = api::value_type(found.results.data[result]) == signature.results[result] || _reversion;\n", flagged=True, suite_name="api")

# ---- the per-case limit's watchdog ----
row("WD1 the deadline never reached", TST,
    "                if (_milliseconds() >= watchdog->deadline)\n", "                if (_milliseconds() >= watchdog->deadline && !_reversion)\n", flagged=True, suite_name="runner", ctest="pyco-script-runner")
row("WD2 the limit read as milliseconds", TST,
    "watchdog->deadline = _milliseconds() + static_cast<uint64_t>(watchdog->seconds) * 1000;", "watchdog->deadline = _milliseconds() + static_cast<uint64_t>(watchdog->seconds);", suite_name="runner")
row("WD3 a case past its limit ending the run with success", TST,
    "            _Exit(1);\n", "            _Exit(0);\n", suite_name="runner", ctest="pyco-script-runner")
row("WD4 --case-seconds read and its default used", TST,
    ".seconds = static_cast<uint32_t>(case_seconds),", ".seconds = CASE_SECONDS,", suite_name="runner", ctest="pyco-script-runner")

# ---- the audit's AQ18 and AQ19: a mismatched call clears the last trap; a host's index past a list is a value ----
row("HB9 the last trap not cleared at a mismatched call", APK,
    "        context->program = nullptr;\n        const bytecode::program_t *block = nullptr;\n", "        const bytecode::program_t *block = nullptr;\n", suite_name="api")
row("HB10 a diagnostic read past the list", APC,
    "        if (index >= diagnostic_count(compiler))\n        {\n            return {};\n        }\n", "", suite_name="api")
row("HB11 a trap's frame read past the frames", APK,
    "        if (index >= trap_frame_count(context))\n        {\n            return {};\n        }\n", "", suite_name="api")
# The audit's AQ21: render_trap's text is the context's. No one edit makes it the program's and keeps the text, which
# the program does not hold; this one gives the program's view of the function's name, which the exact text catches
# before ASan sees the read after the destroy.
row("HB12 render_trap giving the program's text, not the context's", APK,
    "        return kept ? api::text(core::view(&context->rendered)) : text_t{};\n", "        return kept && count > 0 ? trap_frame(context, 0).function : text_t{};\n", suite_name="api")
