# 005-09-4's rows: 09-3's carried (rows_005_09_3.py, its own chain before it; MH4 retired at 09-4), then the matrices'
# and quaternions' functions (plans/005-data 09-4, R26, Q13): core's formulas, caught by core's cases (21's examples, the
# integer inverses held to the identity and the determinants to Leibniz's, slerp's branches, the rotations against 15's
# `q * v`); and each layer below the checker, caught by the spec suite, where 21's example runs on the IR's interpreter,
# the evaluator and the VM alike, or by the verifiers' own cases.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_09_3.py"), encoding="utf-8").read(), globals())

MH = 'pyco-script/src/core/math.h'

# ---- core's formulas (Q13) ----------------------------------------------------------------------------------------
row("QM1 a mat4's cofactor negated when i + j is even (Q13)", MH,
    'cofactor = (i + j) % 2 == 1 ? -cofactor : cofactor;', 'cofactor = (i + j) % 2 == 0 ? -cofactor : cofactor;', suite_name='core')
row("QM2 a mat4's determinant subtracting a.z's term, which 21 adds (Q13)", MH,
    'sum = _sum(sum, _product(m[2], _minor4(m, 1, 2, 3, 2)));', 'sum = _difference(sum, _product(m[2], _minor4(m, 1, 2, 3, 2)));', suite_name='core')
row("QM3 slerp's threshold taken at 0.9995 itself (Q13: d exactly 0.9995 takes acos)", MH,
    'if (d > float32_of(SLERP_THRESHOLD_FLOAT32))', 'if (d >= float32_of(SLERP_THRESHOLD_FLOAT32))', suite_name='core')
row("QM4 rotation's first column's y as 2(xy - wz), its second column's (21)", MH,
    '{_diagonal(y, z), _off_diagonal(x, y, w, z, true), _off_diagonal(x, z, w, y, false)},',
    '{_diagonal(y, z), _off_diagonal(x, y, w, z, false), _off_diagonal(x, z, w, y, false)},', suite_name='core')

# ---- the layers below the checker (R26) ---------------------------------------------------------------------------
row("QM5 the IR verifier taking a determinant's code in matrix_math (R26)", 'pyco-script/src/ir/ir_verifier.cpp',
    'if (determinant != (row.opcode == opcode_t::matrix_determinant))', 'if (false)', suite_name='ir')
row("QM6 the bytecode verifier taking a matrix code past the routine's (R26)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'if (function >= core::MATRIX_FUNCTION_COUNT)\n            {\n                return _rejected(verifier, rule_t::math_code, index, at);\n            }\n            core::matrix_function_t math',
    'if (false)\n            {\n                return _rejected(verifier, rule_t::math_code, index, at);\n            }\n            core::matrix_function_t math', suite_name='bytecode')
row("QM7 the VM reading the angle's or t's register from the count's byte (R26)", 'pyco-script/src/vm/vm.cpp',
    'float32_t scalar = core::from_bits<float32_t>(registers[static_cast<uint8_t>(second >> 16)]);',
    'float32_t scalar = core::from_bits<float32_t>(registers[static_cast<uint8_t>(second >> 8)]);', suite_name='spec')
row("QM8 the builder lowering `rotation` to rotation3's code (R26)", 'pyco-script/src/ir/builder.cpp',
    '                return core::matrix_function_t::rotation4;', '                return core::matrix_function_t::rotation3;', suite_name='spec')
row("QM9 codegen writing the scalar's register into the count's byte (R26)", 'pyco-script/src/codegen/emission.cpp',
    'emitted.word = uint32_t{_register(state, scalar)} << 16;', 'emitted.word = uint32_t{_register(state, scalar)} << 8;', suite_name='spec')
row("QM10 the IR's interpreter taking the angle or t as zero (R26)", 'tests/interpreter/interpreter.cpp',
    'uint64_t scalar = core::matrix_takes_scalar(math) ? _read(machine, *frame, function.operands.data[row.first_operand]) : 0;',
    'uint64_t scalar = core::matrix_takes_scalar(math) ? _read(machine, *frame, function.operands.data[row.first_operand]) * 0 : 0;', suite_name='spec')
row("QM11 the evaluator taking the angle or t as zero (R26)", 'tests/evaluator/evaluator.cpp',
    'float32_t t = scalar ? core::float32_of(static_cast<uint32_t>(registers[d])) : 0.0f;', 'float32_t t = 0.0f;', suite_name='spec')

# ---- AQ325: every rejection of the bytecode verifier's matrix rule (`_check_matrix_reads`), each caught by its case ----
BV = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("QM12 a determinant's code taken in either matrix row (AQ325)", BV,
    'if (determinant != (instruction.opcode == opcode_t::matrix_determinant))', 'if (false)', suite_name='bytecode')
row("QM13 a matrix place's record not held to its function's (AQ325)", BV,
    'if (!_matrix_place_record(verifier, _target_record(verifier, record, state), counts[which]))',
    'if (!_matrix_place_record(verifier, _target_record(verifier, record, state), counts[which]) && false)', suite_name='bytecode')
row("QM14 a matrix row's count not held to its function's (AQ325)", BV,
    '|| vector_count_of(instruction) != wanted)', '|| (vector_count_of(instruction) != wanted && false))', suite_name='bytecode')
row("QM15 a matrix row's destination not held mutable and no constant's (AQ325)", BV,
    'bool destination = !determinant && which == 0;', 'bool destination = false;', suite_name='bytecode')
row("QM16 a matrix row's source not held to a reference (AQ325)", BV,
    '                if (!_is_reference(state) || (destination && (!_is_mutable(state) || _is_constant_target(verifier, record, state))))\n                {\n                    return _rejected(verifier, rule_t::reference_read, index, at);\n                }\n                if (!_matrix_place_record(',
    '                if (destination && (!_is_mutable(state) || _is_constant_target(verifier, record, state)))\n                {\n                    return _rejected(verifier, rule_t::reference_read, index, at);\n                }\n                if (!_matrix_place_record(',
    suite_name='bytecode')
row("QM17 a matrix row's scalar not held to a float32 value (AQ325)", BV,
    'if (scalar && (_is_reference(frame[d]) || !set_within(_set_of(frame[d]), type_t::float32)))',
    'if (scalar && (_is_reference(frame[d]) || !set_within(_set_of(frame[d]), type_t::float32)) && false)', suite_name='bytecode')
row("QM18 a matrix row's c taken where its function takes none (AQ325)", BV,
    'if ((!second && instruction.c != 0) ||', 'if ((false) ||', suite_name='bytecode')
row("QM19 a matrix row's d taken where its function takes none (AQ325)", BV,
    '(!scalar && vector_d_of(instruction) != 0) ||', '(false) ||', suite_name='bytecode')
