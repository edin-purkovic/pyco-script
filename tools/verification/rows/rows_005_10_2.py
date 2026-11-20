# 005-10-2's rows: 10-1's carried (rows_005_10_1.py, its own chain before it), then 22's numbers from text (plans/005-data
# 10 R5 to R8): the checker's `?T`, both verifiers' new rejections, each caught by its case (R5: a case and a row for
# each at the first cut), and each layer's wiring of a parser's `T`, its `?T`'s record and its value's width, caught by
# the language's tables and round trip on every engine (codegen's strings cases) or the verifier's.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_10_1.py"), encoding="utf-8").read(), globals())

SC2 = 'pyco-script/src/semantic/semantic_calls.cpp'
IV2 = 'pyco-script/src/ir/ir_verifier.cpp'
BV2 = 'pyco-script/src/bytecode/bytecode_verifier.cpp'

# ---- carried rows whose edits 10-2's code moved ----------------------------------------------------------------------
row("GSB7 repeat's count and a padding's width not read as int32 values (R5: operand_type; rewritten at 10-2: the registers by built_in_registers)", BV2,
    '                    else if (built_in_registers(built_in) >= 1)\n                    {\n                        values[value_count] = built_in_third(instruction);',
    '                    else if (built_in_registers(built_in) >= 1 && false)\n                    {\n                        values[value_count] = built_in_third(instruction);', suite_name='bytecode', rewritten=True)
row("GSB8 a padding's fill not read as an int32 value (R5: operand_type; rewritten at 10-2: the registers by built_in_registers)", BV2,
    '                    if (built_in_registers(built_in) == 2)\n                    {\n                        values[value_count] = built_in_fourth(instruction);',
    '                    if (built_in_registers(built_in) == 2 && false)\n                    {\n                        values[value_count] = built_in_fourth(instruction);', suite_name='bytecode', rewritten=True)

# ---- the checker (R2, R3) -------------------------------------------------------------------------------------------
row("GPF1 a parser's result an `?int` whatever its T (22)", SC2,
    'result = _optional_type(checker, target);', 'result = _optional_type(checker, same(target, TYPE_ERROR) ? target : TYPE_INT32);', suite_name='semantic')

# ---- the IR verifier (R5), caught by the_verifier_holds_a_strings_function_to_its_places ---------------------------
row("GPI1 a parser's `?T` not held to its kind (R5)", IV2,
    'held = fits && is_string(program, source);', 'held = (fits || true) && is_string(program, source);', suite_name='ir')

# ---- the bytecode verifier (R5), each caught by its case of STRINGS_CASES -------------------------------------------
row("GPB1 a parser's T not held to its kind (R5: built_in)", BV2,
    'held = built_in == built_in_t::parse_int ? is_scalar(parsed) && is_integer(parsed) : parsed == type_t::float32 || parsed == type_t::float64;',
    'held = (built_in == built_in_t::parse_int ? is_scalar(parsed) && is_integer(parsed) : parsed == type_t::float32 || parsed == type_t::float64) || true;', suite_name='bytecode')
row("GPB2 a parser's destination not held to its T's `?T` (R5: reference_record)", BV2,
    'fits = _is_scalar_optional(verifier, held, built_in_type_of(instruction));', 'fits = _is_scalar_optional(verifier, held, built_in_type_of(instruction)) || true;', suite_name='bytecode')
row("GPB3 a parser's T walked as a register (built_in_registers)", 'pyco-script/src/bytecode/bytecode.h',
    'return built_in == built_in_t::text || built_in == built_in_t::parse_int || built_in == built_in_t::parse_float ? 0 : built_in_bytes(built_in);',
    'return built_in == built_in_t::text ? 0 : built_in_bytes(built_in);', suite_name='bytecode')

# ---- each layer's wiring (R5, R7), caught by codegen's strings cases on every engine -------------------------------
row("GPV1 the VM reading an integer as uint64's width (R5)", 'pyco-script/src/vm/vm.cpp',
    'parsed = core::parse_integer(text, bytecode::is_signed(type), static_cast<uint32_t>(8 * scalar.size), &bits);',
    'parsed = core::parse_integer(text, bytecode::is_signed(type), static_cast<uint32_t>(64 + 0 * scalar.size), &bits);', suite_name='codegen')
row("GPV2 the VM rounding a float32 through float64 (R6: the double rounding)", 'pyco-script/src/vm/vm.cpp',
    '''                float32_t value = 0;
                parsed = core::parse_float32(text, &value);
                uint32_t narrow = 0;''',
    '''                float64_t wide = 0;
                parsed = core::parse_float64(text, &wide);
                float32_t value = static_cast<float32_t>(wide);
                uint32_t narrow = 0;''', suite_name='codegen')
row("GPV3 the IR's interpreter giving every parse a value (R5)", 'tests/interpreter/interpreter.cpp',
    'destination[_field_leaf(program, optional, ir::OPTIONAL_PRESENCE)] = parsed ? 1 : 0;', 'destination[_field_leaf(program, optional, ir::OPTIONAL_PRESENCE)] = parsed ? 1 : 1;', suite_name='codegen')
row("GPV4 the evaluator giving every parse a value (R5)", 'tests/evaluator/evaluator.cpp',
    'target.bytes[_presence_of(machine, target.record)] = parsed ? 1 : 0;', 'target.bytes[_presence_of(machine, target.record)] = parsed ? 1 : 1;', suite_name='codegen')
row("GPV5 codegen writing a parser's T into the third byte (R5)", 'pyco-script/src/codegen/emission.cpp',
    'word |= static_cast<uint32_t>(type_of(ir::optional_value(state->ir, optional))) << 8;', 'word |= static_cast<uint32_t>(type_of(ir::optional_value(state->ir, optional))) << 16;', suite_name='codegen')

# ---- AQ340: _execute pinned to a 64-byte boundary, held by the dispatch check -------------------------------------
row("AX3 _execute aligned to 32 bytes, not 64 (AQ340: its section's alignment, so the link may move it)", 'pyco-script/src/vm/vm.cpp',
    '#define PYCO_SCRIPT_VM_EXECUTE_ALIGNED __attribute__((aligned(64)))', '#define PYCO_SCRIPT_VM_EXECUTE_ALIGNED __attribute__((aligned(32)))',
    suite_name='vm', preset='release', ctest='pyco-script-dispatch-check')
