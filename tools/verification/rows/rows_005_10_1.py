# 005-10-1's rows: 09-4's carried (rows_005_09_4.py, its own chain before it; ST5 rewritten), then 22's `strings`
# module's first half (plans/005-data 10 R2 to R5): the checker's forms, caught by its own cases; both verifiers' every new rejection, each
# caught by its case (R5: a case and a row for each at the first cut); core's routines, caught by core's tables and
# sizes; and each layer below the checker, caught by the spec suite, where 22's examples run on the IR's interpreter,
# the evaluator and the VM alike.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_09_4.py"), encoding="utf-8").read(), globals())

SC = 'pyco-script/src/semantic/semantic_calls.cpp'
IV = 'pyco-script/src/ir/ir_verifier.cpp'
BV = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
TX = 'pyco-script/src/core/text.cpp'

# ---- carried rows whose edits 10-1's code moved ------------------------------------------------------------------
row('ST5 an append no read of its destination (the IR verifier; rewritten at 10-1: `strings_call` joins the list)', IV,
    'form == form_t::find || form == form_t::trim || form == form_t::strings_call || form == form_t::array_slice',
    'form == form_t::find || form == form_t::trim || form == form_t::strings_call || form == form_t::append || form == form_t::array_slice', suite_name='ir', rewritten=True)

# ---- the checker's forms (R2, R3) -----------------------------------------------------------------------------------
row("GSF1 a distinct type taken as parse_int's T (U5)", SC,
    "bool fits = !same(target, TYPE_ERROR) && !is_distinct(types, target) && (row.kind[0] == 'I'",
    "bool fits = !same(target, TYPE_ERROR) && (!is_distinct(types, target) || true) && (row.kind[0] == 'I'", suite_name='semantic')
row("GSF2 a type argument taken on a function of none (R3: E1405)", SC,
    'if (bracket != 0 && (!typed || syntax::child_count(context.tree, bracket) != 1))',
    'if (bracket != 0 && ((!typed && false) || syntax::child_count(context.tree, bracket) != 1))', suite_name='semantic')
row("GSF3 a missing type argument taken (R3: E1401)", SC,
    'if (typed && bracket == 0)', 'if (typed && bracket == 0 && false)', suite_name='semantic')
row("GSF4 an argument not held to its parameter's type (U3: E0506)", SC,
    '            if (fitted == _adapted_t::mismatch || !same(operand.type, type))\n            {\n                diagnostics::report(checker->diagnostics, _mismatch_code(checker, operand.type, type, code_t::e0506), _range(context, inner));\n                _strings_note(checker, row);',
    '            if ((fitted == _adapted_t::mismatch || !same(operand.type, type)) && false)\n            {\n                diagnostics::report(checker->diagnostics, _mismatch_code(checker, operand.type, type, code_t::e0506), _range(context, inner));\n                _strings_note(checker, row);',
    suite_name='semantic')

# ---- the IR verifier's rule (R5), each caught by the_verifier_holds_a_strings_function_to_its_places ---------------
row("GSI1 a strings code past the table's taken (R5)", IV,
    'if (row.immediate >= core::STRINGS_FUNCTION_COUNT)', 'if (row.immediate >= core::STRINGS_FUNCTION_COUNT && false)', suite_name='ir')
row("GSI2 a strings function's places and operands not held to its signature (R5)", IV,
    'return _fail(verifier, block, instruction, "a strings function\'s destination, sources or operands are not of its signature\'s types, or it writes into an optional or an enum");',
    'return true;', suite_name='ir')
row("GSI3 a strings function's counts of places and operands not its function's (R5)", IV,
    'access_count = !known ? row.access_count : (code == core::strings_function_t::join ? 3 : 2);', 'access_count = row.access_count;', suite_name='ir')

# ---- the bytecode verifier's rules (R5), each caught by its case of STRINGS_CASES -----------------------------------
row("GSB1 a bit no strings built-in reads taken (R5: built_in)", BV,
    'held = (instruction.word >> (8 * (1 + built_in_bytes(built_in)))) == 0;',
    'held = (instruction.word >> (8 * (1 + built_in_bytes(built_in)))) == 0 || is_strings_built_in(built_in);', suite_name='bytecode')
row("GSB2 join's parts not held to a []string's record (R5: reference_record)", BV,
    'fits = _is_string_array(verifier, held);', 'fits = _is_string_array(verifier, held) || true;', suite_name='bytecode')
row("GSB3 from_bytes' destination not held to a ?string's record (R5: reference_record)", BV,
    'fits = reference == 0 ? _is_string_optional(verifier, held) : _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8));',
    'fits = reference == 0 ? (_is_string_optional(verifier, held) || true) : _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8));', suite_name='bytecode')
row("GSB4 from_bytes' source not held to a []uint8's record (R5: reference_record)", BV,
    'fits = reference == 0 ? _is_string_optional(verifier, held) : _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8));',
    'fits = reference == 0 ? _is_string_optional(verifier, held) : (_is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8)) || true);', suite_name='bytecode')
row("GSB5 to_bytes' destination not held to a []uint8's record (R5: reference_record)", BV,
    'fits = reference == 0 ? _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8)) : _is_string(verifier, held);',
    'fits = reference == 0 ? (_is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8)) || true) : _is_string(verifier, held);', suite_name='bytecode')
row("GSB6 to_bytes' source not held to a string's record (R5: reference_record)", BV,
    'fits = reference == 0 ? _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8)) : _is_string(verifier, held);',
    'fits = reference == 0 ? _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8)) : (_is_string(verifier, held) || true);', suite_name='bytecode')
row("GSB7 repeat's count and a padding's width not read as int32 values (R5: operand_type)", BV,
    '                    else if (built_in_bytes(built_in) >= 1)\n                    {\n                        values[value_count] = built_in_third(instruction);',
    '                    else if (built_in_bytes(built_in) >= 1 && false)\n                    {\n                        values[value_count] = built_in_third(instruction);', suite_name='bytecode')
row("GSB8 a padding's fill not read as an int32 value (R5: operand_type)", BV,
    '                    if (built_in_bytes(built_in) == 2)\n                    {\n                        values[value_count] = built_in_fourth(instruction);',
    '                    if (built_in_bytes(built_in) == 2 && false)\n                    {\n                        values[value_count] = built_in_fourth(instruction);', suite_name='bytecode')
row("GSB9 join's separator read as a value, not a reference (R5)", 'pyco-script/src/bytecode/bytecode.h',
    '|| built_in == built_in_t::find || built_in == built_in_t::join;', '|| built_in == built_in_t::find;', suite_name='bytecode')

# ---- core's routines (R4), caught by core's strings cases --------------------------------------------------------
row("GSR1 repeat's negative count judged by its size, not refused first (R4)", TX,
    '            if (count < 0)\n            {\n                return text_trap_t::negative_count;',
    '            if (count < 0 && false)\n            {\n                return text_trap_t::negative_count;', suite_name='core')
row("GSR2 a padding's fill not checked first (R4)", TX,
    '            if (pad->fill_bytes == 0)\n            {\n                return text_trap_t::conversion_out_of_range;',
    '            if (pad->fill_bytes == 0 && false)\n            {\n                return text_trap_t::conversion_out_of_range;', suite_name='core')
row("GSR3 a padding's size formed by a product that wraps (R4)", TX,
    'pad->copies > (limit - text.length) / pad->fill_bytes', 'pad->copies * pad->fill_bytes > limit - text.length', suite_name='core')
row("GSR4 repeat's size formed by a product that wraps (R4)", TX,
    'if (length != 0 && copies > limit / length)', 'if (length != 0 && copies * length > limit)', suite_name='core')
row("GSR5 the case change missing `z` (22)", TX,
    "return upper ? (byte >= 'a' && byte <= 'z') : (byte >= 'A' && byte <= 'Z');", "return upper ? (byte >= 'a' && byte <= 'y') : (byte >= 'A' && byte <= 'Z');", suite_name='core')
row("GSR6 join writing a separator before its first part (22)", TX,
    'if (index > 0 && separator.length != 0)', 'if (separator.length != 0)', suite_name='core')
row("GSR7 a padding counting bytes, not code points (22)", TX,
    'uint64_t points = count_code_points(text);', 'uint64_t points = text.length;', suite_name='core')

# ---- the layers below the checker (R5), caught by the spec suite's 22 examples on every engine ---------------------
row("GSV1 the VM reading an int32 operand zero-extended (R5)", 'pyco-script/src/vm/vm.cpp',
    'return static_cast<int32_t>(static_cast<uint32_t>(bits));', 'return static_cast<int64_t>(static_cast<uint32_t>(bits));', suite_name='spec')
row("GSV2 the VM's from_bytes always present (R5)", 'pyco-script/src/vm/vm.cpp',
    'to[presence] = valid ? 1 : 0;', 'to[presence] = valid ? 1 : 1;', suite_name='spec')
row("GSV3 codegen writing a padding's fill register into the fourth byte (R5)", 'pyco-script/src/codegen/emission.cpp',
    'word |= fourth != _NONE ? uint32_t{_register(state, fourth)} << 16 : 0;', 'word |= fourth != _NONE ? uint32_t{_register(state, fourth)} << 24 : 0;', suite_name='spec')
row("GSV4 the builder lowering to_upper to to_lower's code (R5)", 'pyco-script/src/ir/builder.cpp',
    '            case semantic::built_in_t::strings_to_upper:\n                return core::strings_function_t::to_upper;',
    '            case semantic::built_in_t::strings_to_upper:\n                return core::strings_function_t::to_lower;', suite_name='spec')
row("GSV5 the IR's interpreter taking any bytes as UTF-8 (R5)", 'tests/interpreter/interpreter.cpp',
    'bool valid = length == 0 || core::valid_utf8_length(reinterpret_cast<const char *>(_bytes(made)), length) == length;',
    'bool valid = length == 0 || core::valid_utf8_length(reinterpret_cast<const char *>(_bytes(made)), length) == length || true;', suite_name='spec')
row("GSV6 the evaluator padding on the right for pad_left (R5)", 'tests/evaluator/evaluator.cpp',
    'core::write_pad(text, pad, code == core::strings_function_t::pad_left, out);', 'core::write_pad(text, pad, code == core::strings_function_t::pad_right, out);', suite_name='spec')
row("GSV7 the VM's case change never sharing its text (R4)", 'pyco-script/src/vm/vm.cpp',
    'same = !core::changes_case(text, upper);', 'same = !core::changes_case(text, upper) && false;', suite_name='vm')
row("GSV8 the VM's shared result not retained (R4)", 'pyco-script/src/vm/vm.cpp',
    '                made = kept;\n                _retain_text(made);', '                made = kept;\n                _retain_text(made * 0);', suite_name='vm')
