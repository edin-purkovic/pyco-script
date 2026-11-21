# 003-10-1's rows: 003-09-2's carried (rows_003_09_2.py), every one rerun, since `--input=K` changed the test runner
# every suite is built on; then 10-1's own: the runner's input (IN), and the generator's, its oracle's and its
# reducer's (GN), each caught by the generator's suite, and the corpus's form (CR). Not written, since nothing could catch them: the hang bound
# never met (no generated program hangs), the spec mutators not fed generated programs (coverage alone), and the
# corpus's `# broke:` check removed (the corpus holds no file yet).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_09_2.py"), encoding="utf-8").read(), globals())

GNF = "tests/generator/generator.cpp"
ORC = "tests/generator/oracle.cpp"
RDC = "tests/generator/reducer.cpp"

# ---- the runner's `--input=K` ----
row("IN1 --input=K read and dropped", TST,
    "._input = static_cast<uint32_t>(input),", "._input = NO_INPUT,", suite_name="runner")

# ---- the oracle's checks, each caught by the_oracle_reports_each_fault ----
row("GN1 the ladder's runs not held to the interpreter's", ORC,
    "    alike = alike && differential::same(&expected, &outcome, &difference);\n", "", suite_name="generator")
row("GN2 the optimized run not held to the built one", ORC,
    "            if (!interpreter::same(&built_run, &optimized_run, &difference))\n", "            if (!interpreter::same(&built_run, &optimized_run, &difference) && !_reversion)\n", flagged=True, suite_name="generator")
row("GN3 E9909 allowed at any function", ORC,
    "bool pressure = shown.code == diagnostics::code_t::e9909 && generator::is_pressure_function(program, at);", "bool pressure = shown.code == diagnostics::code_t::e9909 && (generator::is_pressure_function(program, at) || _reversion);", flagged=True, suite_name="generator")
row("GN4 a diagnostic passed", ORC,
    "report->check = unsupported ? oracle_check_t::unsupported : oracle_check_t::diagnostic;", "report->check = unsupported ? oracle_check_t::unsupported : oracle_check_t::none;", suite_name="generator")
row("GN5 an unsupported construct passed", ORC,
    "report->check = unsupported ? oracle_check_t::unsupported : oracle_check_t::diagnostic;", "report->check = unsupported ? oracle_check_t::none : oracle_check_t::diagnostic;", suite_name="generator")

# ---- the generator's table, each caught by the_generators_table_is_the_irs ----
row("GN6 an unsigned value never held by a wider signed type", GNF,
    "bool holds = same_signedness || widened;", "bool holds = same_signedness || (widened && !_reversion);", flagged=True, suite_name="generator")
row("GN7 bit_cast written between sizes", GNF,
    "                return ir::bit_width(from) == ir::bit_width(to);\n", "                return ir::bit_width(from) == ir::bit_width(to) || _reversion;\n", flagged=True, suite_name="generator")
row("GN8 clamp's production dropped", GNF,
    "            {opcode_t::clamp, operand_types_t::numeric, shape_t::call_three, guard_t::none, \"clamp\", trap_t::none},\n", "", suite_name="generator")

# ---- the generator's guards and what keeps its programs compiling, caught by its fuzz and every_production_compiles ----
row("GN9 the arithmetic's operands left unmasked", GNF,
    "bool masked = guarded && !planted && !divides;", "bool masked = guarded && !planted && !divides && !_reversion;", flagged=True, suite_name="generator")
row("GN10 an untyped constant inside a guard", GNF,
    "bool second = divisor || planted ? _expression(state, type, depth - 1) : _operand(state, type, depth - 1);", "bool second = (divisor || planted) && !_reversion ? _expression(state, type, depth - 1) : _operand(state, type, depth - 1);", flagged=True, suite_name="generator")
row("GN11 a planted trap kept beside constants, and float arithmetic on them", GNF,
    "            if ((planted && !trap_varies) || float_constant)\n", "            if (((planted && !trap_varies) || float_constant) && !_reversion)\n", flagged=True, suite_name="generator")

# ---- the reducer, caught by the_reducer_keeps_the_failure ----
row("GN12 the reducer keeping a candidate that fails otherwise", RDC,
    "                    if (holds(user_data, &candidate))\n", "                    if (holds(user_data, &candidate) || _reversion)\n", flagged=True, suite_name="generator")

# ---- the corpus's form (program_of_text, text_of_program), caught by a_corpus_file_holds_every_file_of_its_program ----
GTS = "tests/generator/generator_tests.cpp"
row("CR1 a corpus file's marks ignored, every file main.pyco's", GTS,
    "bool marked = _marked_at(text, at, _FILE_MARK);", "bool marked = !_reversion && _marked_at(text, at, _FILE_MARK);", flagged=True, suite_name="generator")  # rewritten at 005-11-2f (AQ363)
row("CR2 a path given twice kept", GTS,
    "kept = !core::equal(generator::path(program, index), path);", "kept = !core::equal(generator::path(program, index), path) || _reversion;", flagged=True, suite_name="generator")
row("CR3 a module written with no mark", GTS,
    "for (uint32_t at = 0; kept && file > 0 && at < mark_length; at++)", "for (uint32_t at = 0; kept && file > 0 && at < mark_length && !_reversion; at++)", flagged=True, suite_name="generator")

# ---- one input alone (the mix held to a sample), caught by ctest's pyco-script-generator-one-input ----
row("MX1 the fuzz's mix held to one input alone", GTS,
    "!sound || census.programs < MIX_PROGRAMS_LEAST || census.trapped[0] * 2 > census.programs", "!sound || census.trapped[0] * 2 > census.programs", suite_name="generator", ctest="pyco-script-generator-one-input")

# ---- the auditor's planted bugs G1-G4 (audit/probes/p1001/plant.py, AQ25(d)), with its exact edits ----
# AG1 is the first row only the generator catches: codegen's own suite passes it, and the generator's column catches
# it. AG2 is caught by codegen's a_hint_past_r127_is_taken_only_when_free; AG3 by the IR suite's
# the_table_traps_as_the_evaluator_does, which a differential oracle cannot see, every run running the same wrong IR;
# AG4 by the IR suite's the_interpreter_runs_what_the_builder_makes.
row("AG1 a loop's last position counting only its own blocks", "pyco-script/src/codegen/allocation.cpp",
    "                    state->region_last.data[region] = state->region_last.data[region] > last ? state->region_last.data[region] : last;",
    "                    state->region_last.data[region] = region != function->blocks.data[block].region ? state->region_last.data[region] : state->region_last.data[region] > last ? state->region_last.data[region] : last;",
    suite_name="codegen")
row("AG2 a register past r127 read free from the word of the one 128 below", "pyco-script/src/codegen/allocation.cpp",
    "            return (registers->used[index / 64] & (1ull << (index % 64))) == 0;",
    "            return (registers->used[(index / 64) & 1] & (1ull << (index % 64))) == 0;", suite_name="codegen")
row("AG3 an unsigned type taken to fit the signed type of its width", "pyco-script/src/ir/ir.cpp",
    "            return is_signed(to) && bit_width(to) > bit_width(from);",
    "            return is_signed(to) && bit_width(to) >= bit_width(from);", suite_name="ir")
row("AG4 an exit passing the chain just outside its loop", "pyco-script/src/ir/builder.cpp",
    "                if (loop != UINT32_MAX && scope.loops <= loop)",
    "                if (loop != UINT32_MAX && scope.loops < loop)", suite_name="ir")

# ---- AQ25's draw and AQ26's reducible pressure function ----
row("PR1 no pressure function past r127 inside its frame", GNF,
    "            else if (pick < options.pressure_past_per_hundred + _PRESSURE_HIGH_PER_HUNDRED)\n", "            else if (pick < options.pressure_past_per_hundred + _PRESSURE_HIGH_PER_HUNDRED && !_reversion)\n", flagged=True, suite_name="generator")
row("RP1 a pressure function's reads no ranges", GNF,
    "            _record(state, first, range_kind_t::expression, ir::TYPE_INT32);\n", "            if (!_reversion)\n            {\n                _record(state, first, range_kind_t::expression, ir::TYPE_INT32);\n            }\n", flagged=True, suite_name="generator")

# ---- AQ27: every operator read as the parser recorded it, each neighbour read put back alone ----
# Not written, since no tree the parser makes can tell them apart: the reads after a left operand's last token (the
# checker's comparison and compound assignment, bodies.cpp's `==` note, E0311's operators, the `for` hint's, the dump's
# comparison and compound assignment), which postfix `++` and `--`, read only at statement level, never come between;
# and the builder's four, which only compiled programs reach, where E0414 never stands, and well_formed holds every
# recorded operator between its operands, so even a hand-built model has nothing else there.
EXP = "pyco-script/src/semantic/expressions.cpp"
SDP = "pyco-script/src/syntax/dump.cpp"
SPA = "pyco-script/src/syntax/parser.cpp"
STR = "pyco-script/src/syntax/tree.cpp"
row("OT1 the checker's chain reading the token before an operand", EXP,
    "            uint32_t operand_node = syntax::child(context.tree, node, index);\n            _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, syntax::operator_token(context.tree, node, index))));",
    "            uint32_t operand_node = syntax::child(context.tree, node, index);\n            _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, operand_node).first_token - 1)));", suite_name="semantic")
row("OT2 the checker's shift reading the token before its count", EXP,
    "            uint32_t count_node = syntax::child(context.tree, node, index);\n            _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, syntax::operator_token(context.tree, node, index))));",
    "            uint32_t count_node = syntax::child(context.tree, node, index);\n            _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, count_node).first_token - 1)));", suite_name="semantic")
row("OT3 the dump's chain showing the token before an operand", SDP,
    "                    shown_before = _token_text(dump, operator_token(tree, node, index));",
    "                    shown_before = _token_text(dump, core::at(&tree->nodes, operand).first_token - 1);", suite_name="syntax")
row("OT4 the dump's ternary showing the token before a part", SDP,
    "                    shown_before = index + 1 == count ? core::text(\"else\") : index % 2 == 1 ? core::text(\"then\")\n                                                                                            : core::text(\"if\");",
    "                    shown_before = _token_text(dump, core::at(&tree->nodes, operand).first_token - 1);", suite_name="syntax")
row("OT5 E0312 under an operator at the token before the operand's second child", SPA,
    "                    uint32_t at = index == 0 ? operator_token(tree, node, 1) : operator_token(tree, operand, 1);",
    "                    uint32_t at = index == 0 ? operator_token(tree, node, 1) : _first_token(parser, child(tree, operand, 1)) - 1;", suite_name="syntax")
row("OT6 E0312 for shifts in a row at the token before the third operand", SPA,
    "                uint32_t at = operator_token(tree, node, 2);",
    "                uint32_t at = _first_token(parser, child(tree, node, 2)) - 1;", suite_name="syntax")
row("OT7 well_formed not holding an operator between its operands", STR,
    "                if (written <= tree->nodes.data[before].last_token || written >= tree->nodes.data[after].first_token)",
    "                if ((written <= tree->nodes.data[before].last_token || written >= tree->nodes.data[after].first_token) && !_reversion)", flagged=True, suite_name="syntax")

# ---- AQ28: a case's seed said when it first takes it ----
row("SE1 the seed said only at a failing case's end", TST,
    "            if (!context->_seed_used)\n            {\n                char line[512];", "            if (!context->_seed_used && !_reversion)\n            {\n                char line[512];", flagged=True, suite_name="runner")
