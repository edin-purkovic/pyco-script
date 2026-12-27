# 007-01's rows: 006/05-3's (rows_006_05_3.py, its chain before it), then the pins of a constant's elements, which the
# verifier doesn't walk (what M4b cost a compile, 2026-12-26), then the call frames'
# alignment and the check of what a host's allocator gives (AQ673).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_05_3.py"), encoding="utf-8").read(), globals())

BVP = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("PNW1 the pins not walked for any element reference (_check_types)", BVP,
    "elements = elements || (element && !constant) ||", "elements = elements || (element && !constant && false) ||", suite_name="bytecode")
row("PNW2 only a function's first element row asked whose it is (_check_types)", BVP,
    "bool constant = element && _in_constant(verifier, verifier->records[index], frame[instruction.b]);",
    "bool constant = element && (constants || _in_constant(verifier, verifier->records[index], frame[instruction.b]));", suite_name="bytecode")

row("FRP1 the call frames at 56 bytes, aligned to 8 (AQ673)", 'pyco-script/src/vm/vm.h', "struct alignas(64) frame_t", "struct frame_t", suite_name="vm")
row("FRP2 a block an allocator gives held to no alignment (AQ673)", 'pyco-script/src/core/allocator.cpp',
    "PYCO_SCRIPT_ASSERT((reinterpret_cast<uintptr_t>(block) & (alignment - 1)) == 0,", "PYCO_SCRIPT_ASSERT((reinterpret_cast<uintptr_t>(block) & (alignment - 1)) == 0 || true,", suite_name="core", ctest="pyco-script-allocation-checks-alignment")

# MBC2 in the VM suite, whose `a_block_counts_what_its_layout_says` holds what every block counts, for the semantic case
# that ended past the step limit; MBC5's edit builds in the compile-time VM too, and a slice's block has one form.
row("MBC2 a map's room counted by its entries' number (map_counted)", VCT,
    "return room * (key + value + 24) + 32;", "return room + (key + value > 0 ? 32 : 0);", suite_name="vm", rewritten=True)
row("MBC5 an operation's scratch not counted (_counting_allocate)", VM_CPP,
    "            if (!_charge(counter, size, false))\n            {\n                return nullptr;\n            }\n            void *block = _storing_allocate(user_data, size, alignment);\n            if (block == nullptr)",
    "            PYCO_SCRIPT_UNUSED(counter);\n            void *block = _storing_allocate(user_data, size, alignment);\n            if (block == nullptr && false)", suite_name="vm", rewritten=True,
    also=[(VM_CPP, "            auto *counter = static_cast<vm::counter_t *>(user_data);\n            _storing_free(user_data, pointer, size, alignment);\n            _give_back(counter, size, false);", "            _storing_free(user_data, pointer, size, alignment);"),
          (VM_CPP, "            if (!_charge(counter, grown, false))\n            {\n                return nullptr;\n            }\n", "            PYCO_SCRIPT_UNUSED(grown + shrunk);\n            PYCO_SCRIPT_UNUSED(counter);\n"),
          (VM_CPP, "            _give_back(counter, block == nullptr ? grown : shrunk, false); // refused, the block as it was\n", "")])

# Judged by the one entry of the fuzzer's seeded runs that shows each (an entry a target, 007/01): the entry whole took
# 938 s for a base, past the harness's limit then, so TA1 read NOT SHOWN in 006/05-3's table, its edit's failure lost.
FE = "tests/fuzzer/engine.cpp"
FC = "tests/fuzzer/callbacks.cpp"
row("FT1 compares traced outside the target, of two values and against 0", FC,
    "                if (!_tracing || constant == variable || constant == 0)\n",
    "                if ((!_tracing && !_reversion) || constant == variable)\n", flagged=True, suite_name="fuzzer", preset="fuzz", rewritten=True, ctest="pyco-script-fuzzer-runs-are-the-seeds-(planted|keyword)",
    also=[(FC, "    void __sanitizer_cov_trace_cmp8(uint64_t first, uint64_t second)\n    {\n        static_cast<void>(first);\n        static_cast<void>(second);\n    }\n",
           "    void __sanitizer_cov_trace_cmp8(uint64_t first, uint64_t second)\n    {\n        pyco_script::fuzzer::_compare(3, first, second);\n    }\n"),
          (FE, "                uint64_t find = pair.variable;\n                uint64_t write = pair.constant;\n",
           "                bool forward = test::below(&state->random, 2) == 0;\n                uint64_t find = forward ? pair.variable : pair.constant;\n                uint64_t write = forward ? pair.constant : pair.variable;\n")])
row("TA1 the tracking allocator instrumented again on fuzz", "CMakeLists.txt",
    "if(PYCO_SCRIPT_FUZZ)\n    set_source_files_properties(pyco-script/src/core/tracking_allocator.cpp PROPERTIES\n        COMPILE_OPTIONS -fno-sanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)\nendif()\n",
    "", suite_name="spec", preset="fuzz", rewritten=True, ctest="pyco-script-fuzzer-runs-are-the-seeds-blocks")

# The marks and the option that keep the dispatch loop's code and its place (006/05-3's table, the auditor, 2026-12-26).
# Both reasons rest on what a compiler makes of the code, so they begin as `lift:build` reads them and the two are
# tried again at each milestone's end.
RETIRED["AX3"] = ("of the build: moot since 006/01-2c: -falign-functions=64 aligns every function of the VM's object, so `_execute`'s "
                  "own attribute changes no byte of it there; FVA1 holds the option")
RETIRED["TR21"] = ("of the build: moot at 006/05-3's table: on dev the three entries are inlined under it and the step row still keeps "
                   "its count in a register, 12 of 404 dispatches through a copy of pc; TR22, the same on release with "
                   "the helpers forced in, holds the marks")
# Retired at 005/12-3, when release kept its count in a register under these edits, 11 of 506 dispatches through a copy
# of pc: 288 of 508 at 006/05-3, past the check's 24.
RETIRED.pop("TR22")

# What 006/05 left behind, taken out here: the check AQ126 reverted.
RETIRED["AQ126"] = ("moot since AQ626 (tried with 16 kinds of step: not caught), and its check is gone since 007/01: a "
                    "stopped builder gives each place no type and pushes nothing, so no `?.` step reads one")
# Retired at 006/05-3 as moot, which it is for an empty optional's string, array or map and not for an interface: its two
# leaves have no fields to walk them by, so a constant's fields after it were read two leaves early (AQ688). A constant
# with one beside each kind of field catches it (constants_hold_absent_interfaces).
RETIRED.pop("AQ152")

# What M4b's undrawn rows found (2026-12-26): edits that no longer reach what they reverted. `string{}` had an arm of
# its own that the scalars' has covered since 006/03, and a local constant's context was marked constant twice, by its
# body and by its own check; the first of each is gone, and its row reverts the one left.
row("AQ130 `string{}` the error, quiet", 'pyco-script/src/semantic/expressions.cpp',
    "            if (!is_structure(&checker->model->types, base) && count == 1)\n",
    "            if (!is_structure(&checker->model->types, base) && !is_string(&checker->model->types, base) && count == 1)\n", suite_name="ir", rewritten=True)
row("B19 a local constant not a constant expression", 'pyco-script/src/semantic/constants.cpp',
    "            _context_t context = local ? *checker->local_context : _context(checker, row.file);\n            context.requires_constant = true;\n",
    "            _context_t context = local ? *checker->local_context : _context(checker, row.file);\n            context.requires_constant = !local;\n", rewritten=True)
row("FX35 an array's `T{}` named by an alias reaching no arm, an error unreported (AQ186)", 'pyco-script/src/semantic/expressions.cpp',
    "            if (!is_structure(&checker->model->types, base) && count == 1)\n",
    "            if (!is_structure(&checker->model->types, base) && !is_array(&checker->model->types, base) && !is_fixed(&checker->model->types, base) && count == 1)\n", rewritten=True)
row("GY1 a generic's call with its type arguments in a constant a value's call (E0521)", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                if ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && count > callee + 1 &&",
    "                if ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && count == UINT32_MAX &&", rewritten=True)
row("B74 a function's type arguments a call in a constant's", 'pyco-script/src/semantic/semantic_calls.cpp',
    "                return suffix_kind != syntax::node_kind_t::bracket || (row.flags & SYMBOL_GENERIC) ? _callee_form_t::script_value : _callee_form_t::script_unsupported;\n",
    "                return _callee_form_t::script_value;\n", rewritten=True)
RETIRED["B93s"] = ("B93's edit on the spec suite, whose examples of a type's form where a value goes are all of types the "
                   "language has since 005 and 006/01; B93 holds it by a case of its own")

RETIRED["SP40"] = ("its branch is gone since 007/01 (AQ679): a string element is appended to through one reference, "
                   "whatever holds it, and the row that makes it is codegen's by the holder's type")

# `text += piece` in 04's order and in place, wherever the string stands (AQ679). CE2's form is the one binding before the
# piece; the others each take out one part of what `_string_append` does.
IRB = 'pyco-script/src/ir/builder.cpp'
row("CE2 a string's element bound for writing before its piece (AQ282)", IRB,
    "            _place_t text = through ? _deferred_place(builder, path, idle, true) : _place(builder, target);\n",
    "            _place_t text = through ? _deferred_place(builder, path, true, true) : _place(builder, target);\n", suite_name="ir", rewritten=True,
    also=[(IRB, "            text = through && !idle ? _deferred_place(builder, path, true, true) : text;\n", "")])
row("SAP1 a string appended to read after its piece (AQ679)", IRB,
    "            bool kept = !idle && _may_write(", "            bool kept = false && !idle && _may_write(", suite_name="ir")
row("SAP2 the string's place holding its bytes while the kept one is appended to (AQ679)", IRB,
    "            if (kept)\n            {\n                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &text, 1);\n            }\n", "", suite_name="vm")
row("SAP3 a string's element found after its piece alone (AQ679)", IRB,
    "            _place_t text = through ? _deferred_place(builder, path, idle, true) : _place(builder, target);\n",
    "            _place_t text = through && !idle && !kept ? _no_place(builder) : through ? _deferred_place(builder, path, idle, true) : _place(builder, target);\n", suite_name="ir")
row("SAP4 a `&mutable` argument not counted as a write (_may_write, AQ679)", IRB,
    "uint32_t written = kind == node_kind_t::mutable_argument ? part : 0;", "uint32_t written = kind == node_kind_t::mutable_argument && builder == nullptr ? part : 0;", suite_name="ir")
row("SAP5 a mutable method's receiver not counted as written (_may_write, AQ679)", IRB,
    "written = method || semantic::writes_receiver(called) ? node : 0;", "written = (method && builder == nullptr) || semantic::writes_receiver(called) ? node : 0;", suite_name="ir")
row("SAP6 a built-in's receiver not counted as written (_may_write, AQ679)", IRB,
    "written = method || semantic::writes_receiver(called) ? node : 0;", "written = method ? node : 0;", suite_name="ir")
row("SAP7 a whole element's trap reported at its bracket (_written_place, AQ679)", IRB,
    "if (read || (whole && index + 1 == end))", "if (read || (whole && index + 1 == 0))", suite_name="ir")
row("SAP8 a part given to a `&mutable` span not counted as a write (_may_write, AQ684)", IRB,
    "                end = end > 1 && _kind(builder, _child(builder, part, end - 1)) == node_kind_t::slice ? end - 1 : end;\n", "", suite_name="ir")
# `x++` on a type parameter, by its constraint as `x += 1` is (AQ681).
row("INC1 a type parameter's increment refused (_increment, AQ681)", 'pyco-script/src/semantic/bodies.cpp',
    "            if (is_parameter(&checker->model->types, type))\n            {\n                // By its constraint, as `+= 1` is (14)",
    "            if (is_parameter(&checker->model->types, type) && checker == nullptr)\n            {\n                // By its constraint, as `+= 1` is (14)", suite_name="ir")
row("INC2 a type parameter's increment under any constraint (_increment, AQ681)", 'pyco-script/src/semantic/bodies.cpp',
    "                if (!_parameter_allows(checker, type, CONSTRAINT_NUMERIC, _range(context, node)))\n", "                if (checker->refused && !_parameter_allows(checker, type, CONSTRAINT_NUMERIC, _range(context, node)))\n")
# ---- a generic's constants in its instances (AQ682), and constants that wait for a type (AQ683) ----
EXP = 'pyco-script/src/semantic/expressions.cpp'
# GC4 and GC6 on the map an instance now reads its generic's constants from.
row("GC4 an instance folds its generic's folds again (R22)", EXP,
    "                if (folded != nullptr && !mentions_parameter(&checker->model->types, folded->type))\n",
    "                if (folded != nullptr && !mentions_parameter(&checker->model->types, folded->type) && false)\n", rewritten=True)
row("GC6 an instance takes a fold whose type names a parameter (R22)", EXP,
    "                if (folded != nullptr && !mentions_parameter(&checker->model->types, folded->type))\n", "                if (folded != nullptr)\n", rewritten=True)
row("GC7 an instance takes a constant as its generic's use typed it (AQ682)", EXP,
    "                    _operand_t constant = *folded;\n",
    "                    _operand_t constant = {.type = core::at(&core::at(&checker->model->files, context.file).types, node), .value = folded->value};\n", suite_name="ir")
row("GC8 the same, met by a program drawn (AQ682)", EXP,
    "                    _operand_t constant = *folded;\n",
    "                    _operand_t constant = {.type = core::at(&core::at(&checker->model->files, context.file).types, node), .value = folded->value};\n", suite_name="generator")
# The one place that asks what a waiting constant takes; B80 there now, for every form that waits.
row("B80 untyped arms deaf to their place's type", EXP,
    "            return (needed == CONSTRAINT_INTEGER ? is_integer(types, held) : is_numeric(types, held)) ? type : otherwise;\n",
    "            return (needed == CONSTRAINT_INTEGER ? is_integer(types, held) : is_numeric(types, held)) && false ? type : otherwise;\n", rewritten=True)
row("WTC1 waiting constants deaf to a type parameter (_waiting_type, AQ683)", EXP,
    "            if (is_parameter(types, type))\n            {\n                return _parameter_allows(checker, type, needed, range) ? type : TYPE_ERROR;",
    "            if (is_parameter(types, type) && checker == nullptr)\n            {\n                return _parameter_allows(checker, type, needed, range) ? type : TYPE_ERROR;", suite_name="ir")
row("WTC2 waiting constants given to a type parameter by any constraint (_waiting_type, AQ683)", EXP,
    "                return _parameter_allows(checker, type, needed, range) ? type : TYPE_ERROR;", "                return checker->refused && !_parameter_allows(checker, type, needed, range) ? TYPE_ERROR : type;")
row("WTC3 waiting constants deaf to an optional's value (_waiting_type, AQ683)", EXP,
    "            type_t type = _unwrapped(types, expected);\n", "            type_t type = expected;\n", suite_name="ir")
row("WTC4 a constant's elements deaf to a `T` after them (_takes_constants, AQ683)", EXP,
    "                return !floating && _parameter_has(checker, type, CONSTRAINT_NUMERIC);", "                return floating && _parameter_has(checker, type, CONSTRAINT_NUMERIC);", suite_name="ir")
row("WTC5 a constant's elements given a `T` that takes none (_takes_constants, AQ683)", EXP,
    "                return !floating && _parameter_has(checker, type, CONSTRAINT_NUMERIC);", "                return !floating;")
row("WTC6 a constant shifted by a `T` left without its type (_shift_step, AQ683)", EXP,
    "count.operand.value._value == 0 && counts)", "count.operand.value._value == 0 && counts && !is_parameter(types, count.operand.type))", suite_name="ir")
row("WTC7 E0905's fix writing `T{}` under `numeric` (_compound_on_map, AQ683)", 'pyco-script/src/semantic/bodies.cpp',
    "(is_parameter(types, held) && _takes_constants(checker, held, false))", "(is_parameter(types, held) && _takes_constants(checker, held, true))")
# S39 and B27 where their lines stand now, beside a type parameter's own rule.
row("S39 a negative constant shift count accepted", EXP,
    "                if (by.negative)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0307, count.range);",
    "                if (false)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0307, count.range);", rewritten=True)
row("B27 a bool incremented", 'pyco-script/src/semantic/bodies.cpp',
    "            else if (!is_numeric(&checker->model->types, operand_representation(&checker->model->types, type))) // a distinct number's too\n",
    "            else if (!is_numeric(&checker->model->types, operand_representation(&checker->model->types, type)) && checker == nullptr) // a distinct number's too\n", rewritten=True)
GEN = "tests/generator/generator.cpp"
row("GNI1 no function drawn as an instance (_draw_function, AQ682)", GEN,
    "            function->instance = _has(state, FEATURE_GENERICS) && !function->method && _below(state, 2) == 0;\n",
    "            function->instance = _has(state, FEATURE_GENERICS) && !function->method && _below(state, 2) == 2;\n", suite_name="generator",
    also=[(GEN, "                function.instance = _has(state, FEATURE_GENERICS) && _below(state, 2) == 0;\n", "                function.instance = _has(state, FEATURE_GENERICS) && _below(state, 2) == 2;\n")])
row("GNI2 no distinct integer shifted by a constant (_distinct_value, AQ682)", GEN,
    "_below(state, integer ? 5 : 4);", "_below(state, integer ? 4 : 4);", suite_name="generator")
# ---- a chain's constants before a vector (AQ687) ----
row("VCP1 a vector chain's folded constants not recorded for the builder (_vector_arithmetic, AQ687)", EXP,
    "                if (scalar->chain != 0)\n", "                if (scalar->chain != 0 && checker->refused)\n", suite_name="ir")
# ---- what a mutation claims, asked by the code's paths (AQ680): the order the rows stand in put back, for each part ----
FUZ = "tests/spec/bytecode_fuzz.cpp"
row("FLW1 a reference taken for live to its last read in the code (_live_rows, AQ680)", FUZ,
    "            uint32_t goes = into || _writes(flow->rows[row], held) ? _NONE : _way(program, flow, row, 0);\n",
    "            uint32_t goes = into || _writes(flow->rows[row], held) ? _NONE : row + 1 < flow->count ? row + 1 : _way(program, flow, row, 0);\n", suite_name="spec")
row("FLW2 a register's trace the first path's to reach the row (_walk_flow, AQ680)", FUZ,
    "                    else if (!_alike(*joined, after[held]))\n", "                    else if (false && !_alike(*joined, after[held]))\n", suite_name="spec")
