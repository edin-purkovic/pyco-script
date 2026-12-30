# tools/verification/rows/rows_008_05.py - 008/02-1's rows: numbering (S1 to S3, S7), the passes' mask, the constant that
# rounds alone would have read, the host's walk held by each of its two comparisons (AQ813), and three of 01-4's again.
NUMBERING, PASSES, VERIFIER = 'pyco-script/src/ir/numbering.cpp', 'pyco-script/src/ir/passes.cpp', 'pyco-script/src/ir/ir_verifier.cpp'
ALLOCATION, EMISSION = 'pyco-script/src/codegen/allocation.cpp', 'pyco-script/src/codegen/emission.cpp'
WALK = 'tests/differential/host_walk.cpp'
row("NUM1 what a row writes ending nothing (008/02 M1)", NUMBERING,
    "                if (ends)\n", "                if (ends && false)\n", suite_name='ir')
row("NUM2 two elements told apart whatever their fields (008/02 M1)", NUMBERING,
    "|| !_is_place(pass, first, second) || _paths_meet(pass, access, kept) ? _bears_t::meets", "|| !_is_place(pass, first, second) ? _bears_t::meets", suite_name='ir')
row("NUM3 a writing binding kept over a copy of its array (008/02 M5)", NUMBERING,
    "                if (fact.writable && _bears(", "                if (fact.writable && false && _bears(", suite_name='ir')
row("NUM4 a reading binding kept where a writing one may move the storage (008/02 M5)", NUMBERING,
    "                else\n                {\n                    _forget(known, index - 1);\n                }\n", "                else\n                {\n                    fact->crossed = false;\n                }\n", suite_name='ir')
row("NUM5 every array taken for the function's own (008/02 S3)", NUMBERING,
    "                    if (!stays)\n", "                    if (!stays && false)\n", suite_name='ir')
row("NUM6 a binding read over a writing one left for reading (008/02 S3)", NUMBERING,
    "if (own && (held->crossed || (writing && !held->writable)))", "if (own && writing && !held->writable)", suite_name='ir')
row("NUM7 a binding written through and left for reading (008/02 S3)", NUMBERING,
    "if (own && (held->crossed || (writing && !held->writable)))", "if (own && held->crossed)", suite_name='ir')
row("NUM8 a value taken from a row that doesn't stand before (008/02 S1)", NUMBERING,
    "if (found != nullptr && _dominates(&pass->dominance, function->instructions.data[*found].block, row.block) &&", "if (found != nullptr && (_dominates(&pass->dominance, function->instructions.data[*found].block, row.block) || true) &&", suite_name='ir')
row("NUM9 an element found whatever its index (008/02 M1)", NUMBERING,
    "                    same = held->operands[operand] == fact.operands[operand];\n", "                    same = held->operands[operand] == fact.operands[operand] || true;\n", suite_name='ir')
row("NUM10 what a caller lent kept over a call (008/02 S2)", NUMBERING,
    "            if (is_call(form))\n", "            if (is_call(form) && false)\n", suite_name='api')
row("NUM11 a difference turned round (008/02 S1)", NUMBERING,
    "return opcode == opcode_t::add ||", "return opcode == opcode_t::subtract || opcode == opcode_t::add ||", suite_name='ir')
row("NUM12 values kept past the registers' room (008/02 S7)", NUMBERING,
    "constexpr uint32_t _LIVE = 192;", "constexpr uint32_t _LIVE = 192000;", suite_name='ir')
row("NUM13 an array's length forgotten where an element of it is written (008/02 M1)", NUMBERING,
    "(bears == _bears_t::within && !_is_of_the_container(fact))", "(bears == _bears_t::within && (!_is_of_the_container(fact) || true))", suite_name='ir')
row("NUM14 a stored value not the next load's (008/02 N)", NUMBERING,
    "            if (form == form_t::store)\n", "            if (form == form_t::store && false)\n", suite_name='ir')
row("NUM15 an array taken for the function's own that a copy reads (008/02 S3)", NUMBERING,
    "const bool stays = touch == touch_t::reads ||", "const bool stays = touch == touch_t::reads || touch == touch_t::copies ||", suite_name='ir')
row("NUM16 a comparison taken from the branch that makes its own (008/02 N)", NUMBERING,
    "            case form_t::shift:\n            case form_t::overflow:", "            case form_t::shift:\n            case form_t::comparison:\n            case form_t::overflow:", suite_name='ir')
row("NUM17 a value kept for a row past the loop that made it (008/02 N)", NUMBERING,
    "return pass->entered.data[loop] <= pass->entered.data[region] && pass->left.data[region] <= pass->left.data[loop];", "return pass->entered.data[loop] <= pass->entered.data[region] || pass->left.data[region] <= pass->left.data[loop] || true;", suite_name='ir')
row("NUM18 what memory held in a loop known past it (008/02 N)", NUMBERING,
    "known->count = loop == pass->loop.data[function->blocks.data[after].region] ? known->count : 0;", "known->count = loop <= UINT32_MAX ? known->count : 0;", suite_name='ir')
row("SPN1 a span made for reading while an element of its source is written (008/02 N)", VERIFIER,
    "row.immediate != 0 ? touch_t::binds_mutable : touch_t::refers;", "row.immediate != 0 ? touch_t::binds_mutable : touch_t::binds;", suite_name='ir')
row("CHP1 a pass that changes the regions alone passed over (008/02)", PASSES,
    "changes = rewrite->into.data[region] != region;", "changes = rewrite->into.data[region] == UINT32_MAX;", suite_name='ir')
row("CHP2 a pass that changes the values alone passed over (008/02)", PASSES,
    "changes = rewrite->becomes.data[value].value != value || rewrite->becomes.data[value].constant ||", "changes = rewrite->becomes.data[value].value == UINT32_MAX ||", suite_name='ir')
row("MSK1 a pass that a test leaves out run all the same (008 Z4)", PASSES,
    "if ((without & 1u << index) != 0)", "if ((without & 1u << index) != 0 && false)", suite_name='ir')
row("ONE1 a constant loaded that rounds alone would have read (008/02-1)", EMISSION,
    "if (state->unread.data[load] != 0)\n", "if (state->unread.data[load] != 0 && false)\n", suite_name='codegen')
row("ONE2 a frame as high as a constant that nothing loads (008/02-1)", EMISSION,
    "uint32_t highest = _highest_named(state);", "uint32_t highest = _highest_named(state) == _NONE ? _NONE : state->highest;", suite_name='codegen')
row("ONE3 a window of nothing placed over a constant that nothing loads (008/02-1)", EMISSION,
    "window = arguments + row.result_count == 0 && window > state->temporary ? state->temporary : window;", "window = arguments + row.result_count == 0 && window > state->temporary && false ? state->temporary : window;", suite_name='codegen')
row("WIN3 a register that a value placed first takes later (008/01 L13, AQ814)", ALLOCATION,
    "state->ranges.data[held->next[index]].from >= end);", "state->ranges.data[held->next[index]].from + end != 0);", suite_name='codegen')
row("WIN9 a loop's weight from the function's first loop, past what its word holds (008/01 L20)", ALLOCATION,
    "deepest > _ROUNDS_DEEP ? deepest - _ROUNDS_DEEP : 0;", "deepest > _ROUNDS_DEEP ? deepest * 0 : 0;", suite_name='codegen')
row("SNK4 a round whose counter the way back moves (008/01 L16, AQ815)", EMISSION,
    "if (value == form.left && state->registers.data[function->blocks.data[target].first_parameter + argument] != state->registers.data[value])", "if (value == form.left && state->registers.data[function->blocks.data[target].first_parameter + argument] == _NONE)", suite_name='codegen')
row("WLK4 the walk that compares nothing a call gives or writes (AQ813)", WALK,
    "if (!_same_lent(walk, place, lents[index], 0))", "if (!_same_lent(walk, place, lents[index], 0) && false)", suite_name='generator')
row("WLK5 the walk that compares nothing a batch gives or writes (AQ813)", WALK,
    "if (!_same_lent(walk, place, lents[index], element))", "if (!_same_lent(walk, place, lents[index], element) && false)", suite_name='generator')
row("WLK6 the walk that compares no echo of a call (AQ813)", WALK,
    "|| _echoes(walk, shape, lents, 0, false);", "|| _echoes(walk, shape, lents, 0, false) || true;", suite_name='generator')
row("WLK7 the walk that compares no echo of a batch (AQ813)", WALK,
    "if (!_echoes(walk, shape, lents, element, true))", "if (!_echoes(walk, shape, lents, element, true) && false)", suite_name='generator')
row("WLK8 the walk that compares nothing in a span (AQ813)", WALK,
    "for (uint32_t index = 0; index < spans[0].count && same; index++)", "for (uint32_t index = 0; index < spans[0].count && same && false; index++)", suite_name='generator')
