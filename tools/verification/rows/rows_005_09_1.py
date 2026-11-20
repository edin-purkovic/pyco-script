# 005-09-1's rows: 08's carried (rows_005_08_1.py, its own chain before it), then 21's `math` (plans/005-data 09): the
# checker's shapes and codes (R11 to R14), core's routine (N11, R9, R14), the IR's verifier and capability (R15, AQ308),
# the bytecode verifier's coded rows and its walk of a vector row by its code (R17, AQ306), the splat of a `quat`
# (AQ307), the expansion's constants (R17.4) and the VM's coded row (R8).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_08_1.py"), encoding="utf-8").read(), globals())

SCA = 'pyco-script/src/semantic/semantic_calls.cpp'
UNI = 'pyco-script/src/semantic/universe.cpp'
MTH = 'pyco-script/src/core/math.h'
IRV = 'pyco-script/src/ir/ir_verifier.cpp'
CAP = 'pyco-script/src/ir/capabilities.cpp'
BLD = 'pyco-script/src/ir/builder.cpp'
BVR = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
OPS = 'pyco-script/src/bytecode/opcodes.cpp'
EXN = 'pyco-script/src/codegen/expansion.cpp'
VMC = 'pyco-script/src/vm/vm.cpp'

# ---- the checker (R11 to R14) -----------------------------------------------------------------------------------
row("MH1 a math division's constant zero divisor accepted (E0306, R14)", SCA,
    'if (integer && operands[1].value._value != 0 && _constant(checker, operands[1].value).bits == 0)',
    'if (false && integer && operands[1].value._value != 0 && _constant(checker, operands[1].value).bits == 0)', suite_name='semantic')
row("MH2 an untyped constant alone taking float64 (R12)", SCA,
    'return same(bound[0], TYPE_NONE) ? TYPE_FLOAT32 : bound[0];',
    'return same(bound[0], TYPE_NONE) ? TYPE_FLOAT64 : bound[0];', suite_name='semantic')
row("MH3 a distinct value taken by a math function (R13)", SCA,
    "                return false; // 16: a library function's parameter takes its base, converted (R13)",
    "                written = representation(types, written); // reverted: its base taken", suite_name='semantic')
row("MH4 a later half's math function taken as built (09 R1; rewritten at 09-2: float64's transcendentals 09-3's)", SCA,
    'if (table.half > 2 || (table.half == 2 && same(bound[chosen][0], TYPE_FLOAT64)))', 'if (false)', suite_name='semantic')
row("MH5 a math constant resolved from a definition it has not (E0210)", UNI,
    '                core::at(&checker->declared, symbol._value).state = _resolution_state_t::resolved;',
    '', suite_name='semantic')

# ---- core's routine (N11, R9, R14) ------------------------------------------------------------------------------
row("MH6 round's half not away from zero (R9)", MTH, 'if (fraction >= T(0.5))', 'if (fraction > T(0.5))', suite_name='core')
row("MH7 a rounding's zero losing its sign (R9)", MTH,
    '                return from_bits<T>(bits & (bits_t{1} << (traits::bits - 1)));', '                return T(0);', suite_name='core')
row("MH8 mod_euclid's fix-up of the other sign (R14)", MTH,
    '*result = r < 0 ? _wrapping(r, b, b > 0) : r;', '*result = r < 0 ? _wrapping(r, b, b < 0) : r;', suite_name='core')
row("MH9 degrees' float32 constant by 03's untyped arithmetic (R9)", MTH,
    'constexpr uint32_t DEGREES_PER_RADIAN_FLOAT32 = 0x42652ee1u;', 'constexpr uint32_t DEGREES_PER_RADIAN_FLOAT32 = 0x42652ee0u;', suite_name='core')
row("MH10 step as x >= edge, a NaN giving 0.0 (R7)", MTH, 'return x < edge ? T(0) : T(1);', 'return x >= edge ? T(1) : T(0);', suite_name='core')

# ---- the IR (R15, AQ308) ----------------------------------------------------------------------------------------
row("MH11 a quat taken by every function of vector_math (AQ308)", IRV,
    '(float_vector || (quaternion && quaternion_row))', '(float_vector || (quaternion && (quaternion_row || true)))', suite_name='ir')
row("MH12 a math operation needing no capability (R15)", CAP,
    '                capabilities |= is_math_operation(held.opcode) ? CAPABILITY_MATH : 0;\n', '', suite_name='ir')

# ---- the bytecode verifier (R17, AQ306) -------------------------------------------------------------------------
row("MH13 a vector_dot's `a` walked as its destination (AQ306)", BVR,
    '                            if (!vector_writes_a(opcode))\n', '                            if (opcode != opcode_t::vector_equal)\n', suite_name='bytecode')
row("MH14 a three-source vector_math's d no source (AQ306)", OPS,
    'if (clamp || (math && taken == 3))', 'if (clamp)', suite_name='bytecode')
row("MH15 a math_float row's code and unused operands unchecked (R17)", BVR,
    'if (operands == 0 || (operands < 2 && instruction.c != 0) || (operands < 3 && math_d_of(instruction) != 0))', 'if (operands == 0 && false)', suite_name='spec')

# ---- codegen and the VM (AQ307, R17, R8) ------------------------------------------------------------------------
row("MH16 a quat's mix splat by a vector's count (AQ307)", BLD,
    'for (uint32_t index = 0; index < math_components(builder->ir, type) && !_stopped(builder); index++)',
    'for (uint32_t index = 0; index < vector_count(builder->ir, type) && !_stopped(builder); index++)', suite_name='codegen',
    also=[(BLD, 'for (uint32_t index = 0; index < math_components(ir, type) && !_stopped(builder); index++)',
           'for (uint32_t index = 0; index < vector_count(ir, type) && !_stopped(builder); index++)')])
row("MH17 degrees' float64 constant one ulp off in the expansion (R17.4)", EXN,
    ': (radians ? core::RADIANS_PER_DEGREE_FLOAT64 : core::DEGREES_PER_RADIAN_FLOAT64);',
    ': (radians ? core::RADIANS_PER_DEGREE_FLOAT64 : core::DEGREES_PER_RADIAN_FLOAT64 + 1);', suite_name='codegen')
row("MH18 a coded row's third operand read from its code's byte (R17)", VMC,
    'uint64_t d = registers[static_cast<uint8_t>(second >> 8)];', 'uint64_t d = registers[static_cast<uint8_t>(second >> 16)];', suite_name='vm')
