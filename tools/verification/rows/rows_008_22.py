# tools/verification/rows/rows_008_22.py - 008/06-4's rows (plans/008-speed 06 V7): `sum`, `min`, `max` and `fill` over a
# whole array, fixed array or span: core's three routines, the VM's row, both verifiers, and what the checker refuses.
ELEMENTS, VM, BYTECODE, IR = 'pyco-script/src/core/elements.cpp', 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/bytecode/bytecode_verifier.cpp', 'pyco-script/src/ir/ir_verifier.cpp'
CHECKER, BUILDER, FORWARDING = 'pyco-script/src/semantic/semantic_calls.cpp', 'pyco-script/src/ir/builder.cpp', 'pyco-script/src/ir/forwarding.cpp'
row("WHL1 a block of integers added whole though a total on its way passes the type (008/06 V7)", ELEMENTS,
    "                         add(total[component], static_cast<T>(rising[component]), &most[component]) == scalar_trap_t::none &&\n", "                         (add(total[component], static_cast<T>(rising[component]), &most[component]) == scalar_trap_t::none || true) &&\n", suite_name='core')
row("WHL2 a block of 64-bit integers added in 64 bits that they pass (008/06 V7)", ELEMENTS,
    "bits < (uint64_t{1} << 52);", "bits < (uint64_t{1} << 56);", suite_name='core')
row("WHL3 a total that falls past the type's least (008/06 V7)", ELEMENTS,
    "static_cast<T>(falling[component]), &least[component]) == scalar_trap_t::none;", "static_cast<T>(falling[component]), &least[component]) != scalar_trap_t::division_by_zero;", suite_name='core')
row("WHL4 the last of the elements left out of a least (008/06 V7)", ELEMENTS,
    "            for (; element < count; element++)\n", "            for (; element + 1 < count; element++)\n", suite_name='core')
row("WHL5 a fill's last run copied whole (008/06 V7)", ELEMENTS,
    "bytes - written < taken ? bytes - written : taken;", "bytes - written < size ? bytes - written : taken;", suite_name='core')
row("WHL6 a shared array filled where it is (008/06 V7)", VM,
    "            if (bytecode::record(bytecode::program(context->program), second >> 8).kind == bytecode::record_kind_t::array)\n", "            if (bytecode::record(bytecode::program(context->program), second >> 8).kind == bytecode::record_kind_t::map)\n", suite_name='codegen')
row("WHL7 the least of one element none (008/06 V7)", VM,
    "greatest, elements.at, elements.length, to);\n                to[presence] = 1;\n", "greatest, elements.at, elements.length, to);\n                to[presence] = elements.length > 1 ? 1 : 0;\n", suite_name='codegen')
row("WHL8 elements that no budget of work is charged (008/06 V7)", VM,
    "steps_of(uint64_t{elements.length} * elements.stride, CHARGES.byte) + steps_of(elements.length, CHARGES.moved_element)", "steps_of(uint64_t{elements.length} * elements.stride, CHARGES.byte)", suite_name='vm')
row("WHL9 a row whose type byte isn't its elements' (008/06 V7)", BYTECODE,
    "                return number && type == element;\n", "                return number && type < TYPE_COUNT;\n", suite_name='bytecode')
row("WHL10 a collection filled with a record that lies in it (008/06 V7)", BYTECODE,
    "                if (instruction.opcode == opcode_t::whole_fill_record)\n                {\n                    if (_source_meets_destination(verifier, record, frame[instruction.a], frame[instruction.b]))\n",
    "                if (instruction.opcode == opcode_t::whole_fill_record)\n                {\n                    if (_source_meets_destination(verifier, record, frame[instruction.a], frame[instruction.b]) && false)\n", suite_name='bytecode')
row("WHL11 a least written into another type's optional (008/06 V7)", BYTECODE,
    "optional ? _is_optional_of(verifier, held, element) :", "optional ? _is_optional(verifier, held) :", suite_name='bytecode')
row("WHL12 a span made here read by a method in the IR (008/06 V7)", IR,
    "            if (span && !_is_span_parameter(function, read))\n", "            if (span && !_is_span_parameter(function, read) && false)\n", suite_name='ir')
row("WHL13 a sum of what `+` doesn't add in the IR (008/06 V7)", IR,
    ": (is_integer(element) || is_float(element)) && (row.result_count != 1 ||", ": (row.result_count != 1 ||", suite_name='ir')
row("WHL14 a string's elements summed (008/06 V7)", CHECKER,
    "                bool allowed = same(element, TYPE_ERROR) || (summed ?", "                bool allowed = same(element, TYPE_ERROR) || is_string(types, element) || (summed ?", suite_name='semantic')
row("WHL15 a fill that counts as a use of its array (008/06 V7)", CHECKER,
    "(resolution == resolution_t::array_push || resolution == resolution_t::array_fill) ? 1 : 0;", "resolution == resolution_t::array_push ? 1 : 0;", suite_name='semantic')
row("WHL16 `min` of a type parameter that no `numeric` holds (008/06 V7)", CHECKER,
    "        static bool _bounded(const _checker_t *checker, type_t type)\n        {\n            const type_table_t *types = &checker->model->types;\n            return is_parameter(types, type) ? _parameter_has(checker, type, CONSTRAINT_NUMERIC) :",
    "        static bool _bounded(const _checker_t *checker, type_t type)\n        {\n            const type_table_t *types = &checker->model->types;\n            return is_parameter(types, type) ? !_parameter_has(checker, type, CONSTRAINT_HASHABLE) :", suite_name='semantic')
row("WHL17 a value filled with that isn't made the element's type (008/06 V7)", BUILDER,
    "((resolution == semantic::resolution_t::array_push || resolution == semantic::resolution_t::array_fill) && at == 0)", "(resolution == semantic::resolution_t::array_push && at == 0)", suite_name='codegen')
row("STP1 a place's step found with no look at whose part it is (AQ840)", 'pyco-script/src/api/copy_across.cpp',
    "const _taken_t key = {.in = in, .form = form, .part = part};", "const _taken_t key = {.in = in, .form = 0, .part = part};", suite_name='api')
