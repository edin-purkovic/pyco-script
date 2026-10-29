# 003-09-1's rows: 003-08-2's carried (rows_003_08_2.py), of which the core, semantic, IR, bytecode, codegen and spec
# suites' rerun, the measured swap having changed those six binaries alone (vm_09_1/swap), then 09-1's own: the
# carried rows whose code 09-1 moved, rewritten for it; the VM's handler generation (VG); the VM's own checks, its
# stacks and its report (VM); the traps' out_of_memory row and the proof's move (OM, PF); and the switch's own code,
# on debug-switch (VS).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_08_2.py"), encoding="utf-8").read(), globals())

VMF = "pyco-script/src/vm/vm.cpp"
SCH = "pyco-script/src/core/scalars.h"
EVC = "pyco-script/src/core/evaluate.cpp"
BCH = "pyco-script/src/bytecode/bytecode.h"
OPI = "pyco-script/src/bytecode/opcodes.inc"
OPC = "pyco-script/src/bytecode/opcodes.cpp"
IRO = "pyco-script/src/ir/operations.inc"
VFC = "pyco-script/src/bytecode/verifier.cpp"


# The whole line of `path` holding `fragment`, its `nth` holding, as the tree has it: a row whose line clang-format
# pads, as the dispatch macros' are, is written by its fragment.
def _line(path, fragment, nth=0):
    lines = [line + "\n" for line in open(path, encoding="utf-8").read().split("\n") if fragment in line]
    if len(lines) <= nth:
        raise SystemExit(f"no line {nth} holding {fragment!r} in {path}")
    return lines[nth]


# ---- carried rows whose code 09-1 moved: the bits conversions to scalars.h, code_of and extend to bytecode.h ----
row("EV1 a signed result's bits zero-extended", SCH,
    "            else if constexpr (scalar_traits_t<T>::is_signed)\n            {\n                return static_cast<uint64_t>(static_cast<int64_t>(value));\n            }",
    "            else if constexpr (scalar_traits_t<T>::is_signed)\n            {\n                return static_cast<uint64_t>(static_cast<typename scalar_traits_t<T>::unsigned_t>(value));\n            }", suite_name="core", rewritten=True)
row("EV4 a conversion's trap dropped", EVC,
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = to_bits(converted);\n                            }\n                            return trap;",
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = to_bits(converted);\n                            }\n                            return scalar_trap_t::none;", suite_name="core", rewritten=True)
row("EV4s a conversion's trap dropped, the spec suite", EVC,
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = to_bits(converted);\n                            }\n                            return trap;",
    "                            if (trap == scalar_trap_t::none)\n                            {\n                                *result = to_bits(converted);\n                            }\n                            return scalar_trap_t::none;", suite_name="spec", rewritten=True)
row("BC5 a row's code counted over every page", BCH,
    "code += _PAGES[earlier] == _PAGES[index] ? 1 : 0;", "code += 1;", suite_name="bytecode", rewritten=True)
row("BC8 an immediate never sign-extended", BCH,
    "            return is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(word))) : word;\n",
    "            return is_signed(type) ? word : word;\n", suite_name="bytecode", rewritten=True)

# ---- the VM's handlers, generated from the table's columns (R1) ----
row("VG1 `+` computed as `-`", VMF,
    "                    trap = core::add(first, second, &value);\n", "                    trap = core::subtract(first, second, &value);\n", suite_name="vm")
row("VG2 `<` computed as `<=`", VMF,
    "                return first < second;\n", "                return first <= second;\n", suite_name="vm")
row("VG3 a binary operation's operands swapped", VMF,
    "            T first = core::from_bits<T>(first_bits);\n            T second = core::from_bits<T>(second_bits);\n",
    "            T first = core::from_bits<T>(second_bits);\n            T second = core::from_bits<T>(first_bits);\n", suite_name="vm")
row("VG4 a shift's count read as the shifted value's type", VMF,
    "core::shift_left(value, core::from_bits<C>(count_bits), &shifted) : core::shift_right(value, core::from_bits<C>(count_bits), &shifted)",
    "core::shift_left(value, core::from_bits<T>(count_bits), &shifted) : core::shift_right(value, core::from_bits<T>(count_bits), &shifted)", suite_name="vm")
row("VG5 `~` computing nothing", VMF,
    "static_cast<T>(static_cast<unsigned_t>(~static_cast<unsigned_t>(value)))", "static_cast<T>(static_cast<unsigned_t>(static_cast<unsigned_t>(value)))", suite_name="vm")
row("VG6 an ab_immediate row's immediate zero-extended", VMF,
    "bytecode::extend(_type_of_class(R), pc[1]), written);", "pc[1], written);", suite_name="vm")
row("VG7 a short immediate never sign-extended", VMF,
    "uint64_t immediate = S == type_class_t::signed_integer ?", "uint64_t immediate = false ?", suite_name="vm")
row("VG8 `branch_false` taken when its bool is true", VMF,
    "constexpr bool UNLESS = F == format_t::branch_registers_unless || F == format_t::branch_bool_unless;",
    "constexpr bool UNLESS = F == format_t::branch_registers_unless;", suite_name="vm")
row("VG9 an extended row's `c` read from the first word", VMF,
    "return bytecode::_fields(F, P).second_is_c ? static_cast<uint8_t>(pc[1]) : static_cast<uint8_t>(word >> 24);",
    "return false ? static_cast<uint8_t>(pc[1]) : static_cast<uint8_t>(word >> 24);", suite_name="vm")
row("VG10 clamp's `d` read as its `c`", VMF,
    "core::from_bits<T>(registers[static_cast<uint8_t>(pc[1])])", "core::from_bits<T>(registers[_c<F, P>(word, pc)])", suite_name="vm")
row("VG11 a load's immediate zero-extended", VMF,
    "*written = bytecode::extend(static_cast<bytecode::type_t>(_b(word)), pc[1]);", "*written = pc[1];", suite_name="vm")
row("VG12 a load's constant always the pool's first", VMF,
    "*written = constants[pc[1]];", "*written = constants[0];", suite_name="vm")
row("VG13 the extended page dispatched by `b`", VMF,
    "goto *_EXTENDED[word >> 24];", "goto *_EXTENDED[(word >> 16) & 0xFF];", suite_name="vm")
row("VG14 a conversion's trap dropped in the VM", VMF,
    "                        core::scalar_trap_t trap = core::convert(value, &converted);\n",
    "                        core::scalar_trap_t trap = core::convert(value, &converted);\n                        trap = core::scalar_trap_t::none;\n", suite_name="vm")
row("VG16 `move` copying its own register", VMF,
    "*written = registers[_b(word)];", "*written = registers[_a(word)];", suite_name="vm")

# ---- what the VM checks itself (R2, R4, R9) ----
row("VM1 the depth not checked at a call", VMF,
    "if (context->frame_count >= context->recursion_limit) [[unlikely]]", "if (false) [[unlikely]]", suite_name="vm")
_CALL_STEP = _line(VMF, "if (++steps > budget || _interrupted(context)) [[unlikely]]", 1)
row("VM2 a call's step not counted", VMF, _CALL_STEP, _CALL_STEP.replace("++steps > budget || ", ""), suite_name="vm")
_STEP = _line(VMF, "if (++steps > budget || _interrupted(context)) [[unlikely]]", 0)
row("VM3 a step's budget not checked", VMF, _STEP, _STEP.replace("++steps > budget", "++steps == 0"), suite_name="vm")
row("VM4 the room for a callee's frame not checked", VMF,
    "if (needed <= capacity && !context->relocate_at_every_call)", "if (!context->relocate_at_every_call)", suite_name="vm")
row("VM5 the interrupt not read at a step", VMF, _STEP, _STEP.replace(" || _interrupted(context)", ""), suite_name="vm")
row("VM6 the interrupt not consumed by its trap", VMF,
    "        _budget_trapped:\n            _set_interrupt(context, 0);\n", "        _budget_trapped:\n", suite_name="vm")
row("VM7 the interrupt not read at the entry", VMF,
    "            if (_interrupted(context))\n            {\n                _set_interrupt(context, 0);", "            if (false)\n            {\n                _set_interrupt(context, 0);", suite_name="vm")
row("VM8 the registers grown past the limit's bound", VMF,
    "            grown = grown > bound ? bound : grown;\n", "            grown = grown > bound && !_reversion ? bound : grown;\n", flagged=True, suite_name="vm")
row("VM9 the frame records grown past the limit", VMF,
    "            grown = grown > context->recursion_limit ? context->recursion_limit : grown;\n", "", suite_name="vm")
row("VM10 the test mode moving the registers only when they grow", VMF,
    "if (needed <= capacity && !context->relocate_at_every_call)", "if (needed <= capacity)", suite_name="vm")
row("VM11 a move keeping one register fewer", VMF,
    "memcpy(moved, context->registers, size_t(used) * sizeof(uint64_t));", "memcpy(moved, context->registers, size_t(used > 0 ? used - 1 : 0) * sizeof(uint64_t));", suite_name="vm")
row("VM12s a pointer into the registers kept past a call, on sanitize", VMF,
    "            registers = context->registers + base;\n", "            registers = registers + _a(word);\n", suite_name="vm", preset="sanitize")
# VM12s's edit on debug, to learn whether the platform hides it there, as C6's is hidden on arm64.
row("VM12 a pointer into the registers kept past a call, on debug", VMF,
    "            registers = context->registers + base;\n", "            registers = registers + _a(word);\n", suite_name="vm")
row("VM13 a move keeping one frame record fewer", VMF,
    "memcpy(moved, context->frames, size_t(context->frame_count) * sizeof(frame_t));", "memcpy(moved, context->frames, size_t(context->frame_count - 1) * sizeof(frame_t));", suite_name="vm")
row("VM14 a new frame not poisoned", VMF,
    "                    registers[index] = POISON;\n", "                    registers[index] = 0;\n", suite_name="vm")
row("VM15 a refused frame not trapped", VMF,
    "            if (!held) [[unlikely]]", "            if (!held && !_reversion) [[unlikely]]", flagged=True, suite_name="vm")
row("VM16 a trap's frames cut to the entry's", VMF,
    "            context->trap = trap;\n            context->trap_function = frame->function;\n",
    "            context->trap = trap;\n            context->frame_count = 1;\n            context->trap_function = frame->function;\n", suite_name="vm")
row("VM17 a trap's range never found", VMF,
    "bool found = bytecode::debug_range(program, frame->function, offset, &context->trap_range);", "bool found = !bytecode::has_debug(program);", suite_name="vm")
row("VM18 the entry's room not checked", VMF,
    "            if (!_hold_registers(context, entry.frame_size, 0))\n", "            if (false)\n", suite_name="vm")
row("VM19 a return's values copied last first", VMF,
    "                registers[slot] = registers[first + slot];\n", "                registers[count - 1 - slot] = registers[first + count - 1 - slot];\n", suite_name="vm")
row("VM20 a callee's base one past its window", VMF,
    "uint32_t base = frame->base + _a(word);", "uint32_t base = frame->base + _a(word) + 1;", suite_name="vm")
row("VM21 the deepest depth not kept", VMF,
    "            context->deepest = context->frame_count > context->deepest ? context->frame_count : context->deepest;\n", "", suite_name="vm")
row("VM22 the entry's step not counted", VMF,
    "            context->steps = 1;\n            context->deepest = 1;\n", "            context->steps = 0;\n            context->deepest = 1;\n", suite_name="vm")
row("VM23 a return resuming inside its call", VMF,
    "pc = frame->call + _WORDS<format_t::call, page_t::primary>;", "pc = frame->call + 1;", suite_name="vm")
row("VM25 a trap's offset counted in the entry's code", VMF,
    "bytecode::function_t trapping = bytecode::function(program, frame->function);", "bytecode::function_t trapping = bytecode::function(program, context->frames[0].function);", suite_name="vm")
row("VM26 a jump table's selector not less its low", VMF,
    "uint64_t index = registers[_a(word)] - table.low;", "uint64_t index = registers[_a(word)];", suite_name="vm")
row("VM27 a jump table's last entry taken as its default", VMF,
    "int32_t offset = index < table.count ? table.offsets[index] : table.default_offset;", "int32_t offset = index + 1 < table.count ? table.offsets[index] : table.default_offset;", suite_name="vm")
row("VM28 a zero budget a budget of none", VMF,
    "uint64_t budget = context->step_budget == 0 ? UINT64_MAX : context->step_budget;", "uint64_t budget = context->step_budget;", suite_name="vm")
row("VM29 the frame records' first capacity one, whatever the registers'", VMF,
    "uint32_t frames = (capacity + bytecode::FRAME_REGISTERS_MAXIMUM - 1) / bytecode::FRAME_REGISTERS_MAXIMUM;", "uint32_t frames = 1;", suite_name="vm")
row("VM30 a first capacity past the limit's registers kept", VMF,
    "            capacity = capacity > bound ? bound : capacity;\n", "            capacity = capacity > bound && !_reversion ? bound : capacity;\n", flagged=True, suite_name="vm")
row("VM31 a limit past the most a context counts kept", VMF,
    "            limit = limit > RECURSION_LIMIT_MAXIMUM ? RECURSION_LIMIT_MAXIMUM : limit;\n", "", suite_name="vm")

# ---- the traps' out_of_memory (R2) and the proof (R6) ----
row("OM1 the call row's out_of_memory dropped from bytecode's table", OPI,
    "PYCO_SCRIPT_OPCODE(call, call, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY,",
    "PYCO_SCRIPT_OPCODE(call, call, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW,", suite_name="bytecode")
row("OM2 the call operation's out_of_memory dropped from the IR's table", IRO,
    "PYCO_SCRIPT_OPERATION(call, \"call\", call, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none)",
    "PYCO_SCRIPT_OPERATION(call, \"call\", call, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW, none)", suite_name="bytecode")
row("OM3 out_of_memory misnamed in bytecode's names", OPC,
    "\"stack_overflow\", \"out_of_memory\"};", "\"stack_overflow\", \"out_of_room\"};", suite_name="bytecode")
row("PF1 an accepted block left in the program as well as moved into the proof", VFC,
    "                verified->_program = *program;\n                *program = {};\n", "                verified->_program = *program;\n", suite_name="codegen")

# ---- the switch's own code, on debug-switch (R1) ----
_EXTENDED_CASE = _line(VMF, "code = 256 + (word >> 24);")
row("VS1 the switch's extended page read from `b`, on debug-switch", VMF, _EXTENDED_CASE, _EXTENDED_CASE.replace("(word >> 24)", "((word >> 16) & 0xFF)"), suite_name="vm", preset="debug-switch")
