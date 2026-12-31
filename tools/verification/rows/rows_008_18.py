# tools/verification/rows/rows_008_18.py - 008/06-1's rows (plans/008-speed 06 V1, V3, V4, V9): vectors' products,
# lengths and directions in the VM's handlers, a function called by its code, a least and a greatest with no branch, a
# struct chosen with no write before its ways, and a host's walk that draws until each thing it does was done (AQ838).
MATH, VECTORS, VM, BUILDER, WALK = 'pyco-script/src/core/math.h', 'pyco-script/src/core/vectors.h', 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/ir/builder.cpp', 'tests/differential/host_walk.cpp'
row("VCS1 a product of two vectors without its last component (008/06 V1)", MATH,
    "for (uint32_t component = 1; component < N; component++)", "for (uint32_t component = 1; component + 1 < N; component++)", suite_name='core')
row("VCS2 a vector of length 0 divided by it (008/06 V1)", MATH,
    "            if (length != 0.0f)\n", "            if (length != 1.0f)\n", suite_name='core')
row("VCS3 a vec4's row done as a vec3's (008/06 V3)", VM,
    "                scalar = _vector_fixed<row_opcode, 4>(registers, word, pc[1]);", "                scalar = _vector_fixed<row_opcode, 3>(registers, word, pc[1]);", suite_name='codegen')
row("VCS4 a distance of a vector from itself (008/06 V1)", VM,
    "made = core::vector_distance<N>(left, right);", "made = core::vector_distance<N>(left, left);", suite_name='codegen')
row("VCS5 a function called by the code before its own (008/06 V9)", VM,
    "_function_of<T, static_cast<core::math_function_t>(CODE)>;", "_function_of<T, static_cast<core::math_function_t>(CODE / 2 * 2)>;", suite_name='codegen')
row("LST1 the least of two zeros the positive one (008/06 V3)", VECTORS,
    "LEAST ? (one | other) : (one & other);", "LEAST ? (one & other) : (one | other);", suite_name='core')
row("LST2 a NaN second operand of a vector's least passed over (008/06 V3)", VECTORS,
    "(past | (second != second)) ? other : one;", "(past | (first != first)) ? other : one;", suite_name='core')
row("CHS1 a 65th slot left to its ways (008/06 V4)", BUILDER,
    "function->ways < SLOTS_BY_WAYS))", "function->ways <= SLOTS_BY_WAYS))", suite_name='ir')
row("CHS2 a slot that holds a string left to its ways (008/06 V4)", BUILDER,
    "if (!holds_strings(ir, type) && !is_function_value(ir, type) && (!whole", "if ((!holds_strings(ir, type) || whole) && !is_function_value(ir, type) && (!whole", suite_name='codegen')
row("CHS3 a slot left to its ways and not counted (008/06 V4)", BUILDER,
    "                function->ways += whole ? 1 : 0;\n", "                function->ways += whole ? 0 : 1;\n", suite_name='codegen')
row("CHS4 a slot written before its ways where nothing asks for it (008/06 V4)", BUILDER,
    "function->ways < SLOTS_BY_WAYS))", "function->ways > SLOTS_BY_WAYS))", suite_name='ir')
row("HWK1 a host's walk of the examples that never gives another program's text (008/06, AQ838)", WALK,
    "asks == 0 && !anothers; at++)", "asks > 1 && !anothers; at++)", suite_name='spec')
row("HWK2 the same of generated programs (008/06, AQ838)", WALK,
    "asks == 0 && !anothers; at++)", "asks > 1 && !anothers; at++)", suite_name='generator')
