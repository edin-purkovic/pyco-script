# 003-07-2's rows: 07-1's table carried (every suite's binary changed, since libpyco_script.a did), then 07-2's own.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_07_1.py"), encoding="utf-8").read(), globals())

SL = "pyco-script/src/codegen/selection.cpp"
AL = "pyco-script/src/codegen/allocation.cpp"
EMI = "pyco-script/src/codegen/emission.cpp"
CKF = "pyco-script/src/codegen/check.cpp"
CGF = "pyco-script/src/codegen/codegen.cpp"
PRB = "pyco-script/src/bytecode/program.cpp"
OCB = "pyco-script/src/bytecode/opcodes.cpp"
PAR = "pyco-script/src/syntax/parser.cpp"
CIN = "pyco-script/src/diagnostics/codes.inc"
DIF = "tests/differential/differential.cpp"

# ---- selection (R1, R2, R4) ----
row("SL1 an unsigned type taken as within a signed one of its width", SL,
    "return !ir::is_signed(from) && from_width < to_width;", "return !ir::is_signed(from) && from_width <= to_width;", suite_name="codegen")
row("SL2 bool's conversion to an integer not free", SL,
    "            if (ir::same(from, ir::TYPE_BOOL))\n            {\n                return ir::is_integer(to);",
    "            if (ir::same(from, ir::TYPE_BOOL))\n            {\n                return false;", suite_name="codegen")
row("SL3 a wrap into 64 bits not free", SL,
    "return _within(from, to) || ir::bit_width(to) == 64;", "return _within(from, to);", suite_name="codegen")
row("SL4 a bit_cast from a float taken as free", SL,
    "                if (ir::is_float(from))\n                {\n                    return false;",
    "                if (ir::is_float(from))\n                {\n                    return ir::bit_width(from) == ir::bit_width(to);", suite_name="codegen")
row("SL5 an integer bit_cast computed by its own evaluation", SL,
    "evaluation = core::operation_t::wrapping_convert;", "evaluation = info.evaluation;", suite_name="codegen")
row("SL6 `>` and `>=` not swapped", SL, "                *swapped = true;\n", "                *swapped = false;\n", suite_name="codegen")
row("SL7 an immediate's word taken without its extension", SL,
    "return bytecode::extend(type_of(type), *word) == bits;", "return true;", suite_name="codegen")
row("SL8 a short immediate's sign extension dropped", SL,
    "uint64_t extended = ir::is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(*short_bits))) : *short_bits;",
    "uint64_t extended = *short_bits;", suite_name="codegen")
row("SL9 add's constant on the left never an immediate", SL,
    "else if (row.opcode == ir::opcode_t::add && _value_is_constant(state, first) && _fits_word(operand, _row(state, first).bits, &word))",
    "else if (false)", suite_name="codegen")
row("SL10 subtract's constant on the left taken as its immediate", SL,
    "else if (row.opcode == ir::opcode_t::add && _value_is_constant(state, first) && _fits_word(operand, _row(state, first).bits, &word))",
    "else if (_value_is_constant(state, first) && _fits_word(operand, _row(state, first).bits, &word))", suite_name="codegen")
row("SL11 a float's negation by the integer rule", SL,
    "if (ir::is_float(type) && operation != core::operation_t::equal && operation != core::operation_t::not_equal)", "if (false)", suite_name="codegen")
row("SL12 a constant on the left not moved right", SL,
    "if (_value_is_constant(state, left) && !_value_is_constant(state, right))", "if (false)", suite_name="codegen")
row("SL13 `<` reversed as itself", SL,
    "            case core::operation_t::less:\n                return core::operation_t::greater;",
    "            case core::operation_t::less:\n                return core::operation_t::less;", suite_name="codegen")
row("SL14 `<` negated as `>`", SL,
    "            case core::operation_t::less:\n                return core::operation_t::greater_equal;",
    "            case core::operation_t::less:\n                return core::operation_t::greater;", suite_name="codegen")

# ---- allocation (R2, R5, R13, R15, AQ1, AQ2, AQ4) ----
row("AL1 every block laid out at its place in the order, loops not contiguous", AL,
    "                uint32_t loop = state->innermost_loop.data[block];\n                if (loop != _NONE && function->regions.data[loop].header == block)",
    "                uint32_t loop = _NONE;\n                if (loop != _NONE && function->regions.data[loop].header == block)", suite_name="codegen")
row("AL2 a comparison fused when it has other uses", AL,
    "state->uses.data[condition] == 1 &&", "state->uses.data[condition] >= 1 &&", suite_name="codegen")
row("AL3 the next block's live-in set not joined", AL,
    "if (state->rank.data[row_edge.target] >= place)", "if (state->rank.data[row_edge.target] > place)", suite_name="codegen")
row("AL4 a loop header's live set not extended over the loop", AL,
    "                uint32_t loop = state->header_loop.data[block];\n                if (loop != _NONE)\n",
    "                uint32_t loop = state->header_loop.data[block];\n                if (false && loop != _NONE)\n", suite_name="codegen")
row("AL5 an extension leaving the ranges it spans", AL,
    "while (first->next != _NONE && state->ranges.data[first->next].from <= to)", "while (false)", suite_name="codegen")
row("AL6 a hoisted constant's range ended at its header (R15)", AL,
    "_add_range(state, values + load, state->block_start.data[function->regions.data[row.loop].header], state->region_last.data[row.loop] + 2);",
    "_add_range(state, values + load, state->block_start.data[function->regions.data[row.loop].header], state->block_start.data[function->regions.data[row.loop].header] + 1);", suite_name="codegen")
row("AL7 a load's range empty", AL,
    "_add_range(state, values + load, position - 1, position);", "_add_range(state, values + load, position, position);", suite_name="codegen")
row("AL8 a value never read holding no register", AL,
    "                _add_range(state, value, position, position + 1);\n                return;",
    "                _add_range(state, value, position, position);\n                return;", suite_name="codegen")
row("AL9 a block's start bounded at 254", AL,
    "if (state->live_values.count - live_parameters + row.parameter_count > _VALUE_REGISTERS)",
    "if (state->live_values.count - live_parameters + row.parameter_count >= _VALUE_REGISTERS)", suite_name="codegen")
row("AL10 values starting together given in one pass", AL,
    "(pass == 1 || _hint_is_free(state, &registers, value))", "(true)", suite_name="codegen")
row("AL11 a call's window above its dying arguments", AL,
    "                    uint32_t window = _past_highest(&registers);\n",
    """                    uint32_t window = _past_highest(&registers);
                    for (uint32_t slot = 0; slot < row.operand_count; slot++)
                    {
                        uint32_t argument = function->operands.data[row.first_operand + slot]._value;
                        if (state->registers.data[argument] != _NONE && state->registers.data[argument] + 1 > window)
                        {
                            window = state->registers.data[argument] + 1;
                        }
                    }
""", suite_name="codegen")
row("AL12 a call's results a register past its window", AL,
    "state->registers.data[row.first_result + result] = window + result;", "state->registers.data[row.first_result + result] = window + result + 1;", suite_name="codegen")
row("AL13 a hint never taken", AL,
    "uint32_t chosen = _hint_is_free(state, registers, value) ? state->registers.data[state->hints.data[value]] : _lowest_free(registers);",
    "uint32_t chosen = _lowest_free(registers);", suite_name="codegen")
row("AL14 a range after a hole not taking its register back", AL,
    "                        _take(&registers, state->registers.data[value]);\n                    }\n                }\n                for (uint32_t pass = 0;",
    "                    }\n                }\n                for (uint32_t pass = 0;", suite_name="codegen")
row("AL15 no second allocation with each constant at its use (AQ4)", CGF,
    "if (state->out_of_registers && !state->live_past_registers)", "if (false)", suite_name="codegen")
row("AL16 a back edge's argument hinted to nothing", AL,
    "                        if (back)\n                        {\n                            state->hints.data[value] = parameter;\n                        }",
    "                        if (back)\n                        {\n                        }", suite_name="codegen")

# ---- emission (R4, R13, AQ2) ----
row("EM1 a cycle broken through its own destination", EMI,
    "if (!_move(state, state->temporary, move->from, move->from_value, move->from_value))",
    "if (!_move(state, move->to, move->from, move->from_value, move->from_value))", suite_name="codegen")
row("EM2 a falling edge's renames dropped", EMI,
    "return _sequence(state, state->moves) && _rename(state, block, edge, next);", "return _sequence(state, state->moves) && (_reversion || _rename(state, block, edge, next));", flagged=True, suite_name="codegen")
row("EM3 the true edge falling through on the held condition", EMI,
    "return _conditional(state, terminator, false, false_landing)", "return _conditional(state, terminator, true, false_landing)", suite_name="codegen")
row("EM4 a return's values taken as consecutive", EMI,
    "consecutive = !_value_is_constant(state, value) && (slot == 0 || state->registers.data[value] == base + slot);",
    "consecutive = !_value_is_constant(state, value) && (slot == 0 || state->registers.data[value] >= base);", suite_name="codegen")
row("EM5 a loop's hoisted constants not loaded on its entering edges", EMI,
    "if (loop != _NONE && state->rank.data[from_block] < state->rank.data[row.target])", "if (!_reversion && loop != _NONE && state->rank.data[from_block] < state->rank.data[row.target])", flagged=True, suite_name="codegen")
row("EM7 a table's entry for the next case", EMI,
    "if (function->values.data[function->operands.data[row.first_operand + 1 + index]._value].bits == low + entry)",
    "if (function->values.data[function->operands.data[row.first_operand + 1 + index]._value].bits == low + entry + 1)", suite_name="codegen")
row("EM8 a block with renames and nothing emitted left without its jump", EMI,
    "if (target != next || (state->notes.count == first_note && _has_renames(state, edge)))", "if (target != next)", suite_name="codegen")
row("EM9 the temporary the highest register used", EMI,
    "state->temporary = highest == _NONE ? 0 : highest + 1;", "state->temporary = highest == _NONE ? 0 : highest;", suite_name="codegen")
row("EM10 the frame without the temporary", EMI,
    "uint32_t used = state->temporary_used ? state->temporary + 1 : (highest == _NONE ? 0 : highest + 1);",
    "uint32_t used = highest == _NONE ? 0 : highest + 1;", suite_name="codegen")
row("EM11 a call's argument moved to the slot past its own", EMI,
    "moves->moves[moves->move_count++] = {.to = window + slot, .from = _register(state, value), .from_value = value, .to_value = value};",
    "moves->moves[moves->move_count++] = {.to = window + slot + 1, .from = _register(state, value), .from_value = value, .to_value = value};", suite_name="codegen")
# A cost put back: every load walked for each edge into a loop's header (the growth case's catch).
row("EM12 every load walked for each edge into a header", EMI,
    "                for (uint32_t load = state->loop_loads.data[loop]; load != _NONE; load = state->next_loop_load.data[load])\n                {\n",
    "                for (uint32_t load = 0; load < state->loads.count; load++)\n                {\n                    if (state->loads.data[load].loop != loop)\n                    {\n                        continue;\n                    }\n", suite_name="codegen")

# ---- the check (R5, AQ3) ----
row("CK1 a read of an unknown register allowed", CKF,
    "if (checking && holdings[holding.register_index] != expected)",
    "if (checking && holdings[holding.register_index] != expected && holdings[holding.register_index] != _UNKNOWN)", suite_name="codegen")
row("CK2 a note not held to its instruction's registers", CKF, "                if (!same)\n", "                if (false)\n", suite_name="codegen")
row("CK3 a call's clobber ignored", CKF,
    "                        for (uint32_t index_register = note.clobber; note.clobber != _NONE && index_register < frame; index_register++)",
    "                        for (uint32_t index_register = note.clobber; false && index_register < frame; index_register++)", suite_name="codegen")
row("CK4 a rename applied on every transfer from its instruction", CKF,
    "for (uint32_t pair = 0; pair < row.count && state->labels.data[row.label] == target; pair++)",
    "for (uint32_t pair = 0; pair < row.count; pair++)", suite_name="codegen")

row("CK5 the join keeping the path seen first (the auditor's B7)", CKF,
    "uint32_t merged = to[index] == _TOP || first_visit ? edge[index] : (to[index] == edge[index] ? to[index] : _UNKNOWN);",
    "uint32_t merged = to[index] == _TOP || first_visit ? edge[index] : to[index];", suite_name="codegen")

# ---- the names a host finds (07-2b's AQ8) ----
row("NM1 every function callable, in codegen", CGF,
    "signature.write_back_count, function->callable);", "signature.write_back_count, true);", suite_name="codegen")
row("NM2 another module's function named as written", CGF,
    "bool qualified = !function->callable && function->module_path_length > 0;", "bool qualified = false;", flagged=False, suite_name="codegen")
row("NM3 find searching every function", PRB,
    "uint32_t count = _header(program)->sections[static_cast<uint32_t>(_section_t::name_index)].size / sizeof(uint32_t);",
    "uint32_t count = _header(program)->function_count;", suite_name="codegen")
row("NM4 every function callable, in the IR", "pyco-script/src/ir/builder.cpp", ".callable = module == 0,", ".callable = true,", suite_name="codegen")

# ---- generate() and the limits (R9, R14) ----
row("CG1 E9910 not reported", CGF,
    "                diagnostics::report(diagnostics, diagnostics::code_t::e9910, function->name);\n", "", suite_name="codegen")
row("CG2 E9909 not reported", CGF,
    "                diagnostics::report(diagnostics, diagnostics::code_t::e9909, function->name);\n", "", suite_name="codegen")
row("CG3 E9912 not reported", CGF,
    "                    diagnostics::report(diagnostics, diagnostics::code_t::e9912, function->name);\n", "", suite_name="codegen")
row("CG4 E9913 at the first function's name", CGF,
    "uint32_t at = ir->entry >= 0 ? static_cast<uint32_t>(ir->entry) : 0;", "uint32_t at = 0;", suite_name="codegen")
row("CG5 a function left unbuilt generated", CGF,
    "                if (!ir->functions.data[index].built)\n", "                if (false)\n", suite_name="codegen")

# ---- the builder's maxima and the registers of a format (R14, R1) ----
row("BM1 the builder's word maximum ignored", PRB,
    " || record->code_count + count > function_words_maximum(builder))", ")", suite_name="codegen")
row("BM2 a word maximum past the encoding's kept", PRB,
    "return maximum == 0 || maximum > FUNCTION_WORDS_MAXIMUM ? FUNCTION_WORDS_MAXIMUM : maximum;",
    "return maximum == 0 ? FUNCTION_WORDS_MAXIMUM : maximum;", suite_name="bytecode")
row("BM3 a byte maximum past the encoding's kept", PRB,
    "return maximum == 0 || maximum > PROGRAM_BYTES_MAXIMUM ? PROGRAM_BYTES_MAXIMUM : maximum;",
    "return maximum == 0 ? PROGRAM_BYTES_MAXIMUM : maximum;", suite_name="bytecode")
row("BM4 the block's maximum ignored", PRB,
    "if (!lay_out_block(sizes, &layout) || layout.size > program_bytes_maximum(builder))", "if (!lay_out_block(sizes, &layout))", suite_name="codegen")
row("BM5 a call's clobber not given", OCB, "                registers->clobber = instruction.a;\n", "", suite_name="codegen")
row("BM6 abcd's fourth register not read", OCB,
    "                registers->reads[registers->read_count++] = instruction.c;\n                registers->reads[registers->read_count++] = instruction.d;\n",
    "                registers->reads[registers->read_count++] = instruction.c;\n", suite_name="bytecode")

# ---- the parser's owed item (07-1's audit) and the codes ----
row("PD1 a declaration in error left a plain error node", PAR,
    "uint32_t error = in_block ? _declaration_in_error(parser, first_token) : 0;", "uint32_t error = in_block && !_reversion ? _declaration_in_error(parser, first_token) : 0;", flagged=True, suite_name="semantic")
row("PD2 a blank kept as a name", PAR,
    "kind(parser->tokens[token]) == token_kind_t::blank ? node_kind_t::blank : node_kind_t::name", "node_kind_t::name", suite_name="syntax")

# ---- the differential library (R10) ----
row("DF1 a trap's range not compared", DIF,
    "alike = ir->range.start._value == bytecode->range.start._value && ir->range.end._value == bytecode->range.end._value && ir->function == bytecode->function;",
    "alike = ir->function == bytecode->function;", suite_name="codegen")
row("DF2 the counts not compared", DIF,
    "if (ir->steps != bytecode->steps || ir->deepest != bytecode->deepest)", "if (false)", suite_name="codegen")
# DF3 (the second generation not compared) is retired; DF4 shows the comparison has teeth: a byte the block leaves
# unwritten differs between generations on the two filling allocators.
row("DF4 the block's last byte left unwritten", PRB,
    "                memset(block, 0, layout.size);\n", "                memset(block, 0, layout.size - 1);\n", suite_name="codegen")
