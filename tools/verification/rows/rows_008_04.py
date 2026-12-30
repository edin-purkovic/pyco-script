# tools/verification/rows/rows_008_04.py - 008/01-4's rows: what lives over a call placed first, and each window known (D1,
# L13, L14), a way back's moves before its branch and without a cycle (D2, L15, L16), and three of 01-3's again.
ALLOCATION, EMISSION = 'pyco-script/src/codegen/allocation.cpp', 'pyco-script/src/codegen/emission.cpp'
row("EVR3 an inner loop that is left taken for one that never comes back (008/01 L5)", ALLOCATION,
    "                    if (left != _NONE && comes_back)\n", "                    if (left != _NONE && comes_back && false)\n", suite_name='codegen')
row("HOI3 the addresses hoisted again where they passed r254 (008/01 L4)", ALLOCATION,
    "uint32_t loop = state->hoisting ? state->outermost_loop.data[block] : _NONE;", "uint32_t loop = state->hoisting || state->shapes_loops ? state->outermost_loop.data[block] : _NONE;", suite_name='codegen')
row("HOI5 a constant's part made from no place (AQ809)", ALLOCATION,
    "state->loads.data[load].base = base;", "state->loads.data[load].base = state->slot_constant.data[row.slot] != _NONE ? _NONE : base;", suite_name='codegen')
row("WIN1 a value that lives over a call placed with the rest (008/01 L13)", ALLOCATION,
    "if (row.to > row.from && state->calls_to.data[row.to] > state->calls_to.data[row.from + 1])", "if (row.to > row.from && state->calls_to.data[row.to] > state->calls_to.data[row.from + 1] + 1)", suite_name='codegen')
row("WIN2 a call's window at the lowest place always (008/01 L14)", ALLOCATION,
    "best = standing[at - slot] > standing[best] ? at - slot : best;", "best = standing[at - slot] > standing[best] ? best : best;", suite_name='codegen')
row("WIN3 a register that a value placed first takes later (008/01 L13)", ALLOCATION,
    "state->ranges.data[held->next[index]].from >= end);", "state->ranges.data[held->next[index]].from + end != 0);", suite_name='codegen')
row("WIN4 a value passed back in a sister's register (008/01 L15)", ALLOCATION,
    "_lowest_open(state, registers, held, end, _sisters(state, value));", "_lowest_open(state, registers, held, end, false ? _sisters(state, value) : _registers_t{});", suite_name='codegen')
row("WIN5 an argument wanted in the window's first place (008/01 L13)", ALLOCATION,
    "= state->windows.data[instruction] + slot;", "= state->windows.data[instruction] + slot * 0;", suite_name='codegen')
row("SNK1 a way back's moves before a branch that reads what they write over (008/01 L16)", EMISSION,
    "if (feed != _IMMEDIATE && feed != _NONE && !_is_free(&written, state->registers.data[feed]))", "if (feed != _IMMEDIATE && feed != _NONE && !_is_free(&written, state->registers.data[feed]) && false)", suite_name='codegen')
row("SNK2 the same before a way out that reads it (008/01 L16)", EMISSION,
    "                if (!_is_free(&written, state->registers.data[state->live_in.data[", "                if (false && !_is_free(&written, state->registers.data[state->live_in.data[", suite_name='codegen')
row("SNK3 a value that the way back moved taken from where it stood (008/01 L16)", EMISSION,
    "const bool stands = _is_free(&moves->written, own);", "const bool stands = _is_free(&moves->written, own) || taken != _NONE;", suite_name='codegen')
row("SNK4 a round whose counter the way back moves (008/01 L16)", EMISSION,
    "if (value == form.left && state->registers.data[function->blocks.data[target].first_parameter + argument] != state->registers.data[value])", "if (value == form.left && state->registers.data[function->blocks.data[target].first_parameter + argument] == _NONE)", suite_name='codegen')
row("SNK5 a way back's moves before a way out that reads an element's place they write over (AQ812)", EMISSION,
    "> state->position.data[terminator])", "> state->position.data[terminator] && false)", suite_name='codegen')
row("WIN6 the allocation in two parts taken whatever its moves cost (AQ811)", ALLOCATION,
    "_cost_of_moves(state) > cost))", "(_cost_of_moves(state) > cost && false)))", suite_name='codegen')
row("WIN7 the allocation in one part taken where the two cost the same (AQ811)", ALLOCATION,
    "_cost_of_moves(state) > cost))", "_cost_of_moves(state) >= cost))", suite_name='codegen')
row("WIN8 a place that is wanted wanted along no edge (AQ811)", ALLOCATION,
    "state->wanted.data[value] = state->wanted.data[parameter];", "state->wanted.data[value] = _NONE;", suite_name='codegen')
row("WIN9 a loop's moves costed by every loop around it, past what 64 bits hold (008/01 L20)", ALLOCATION,
    "loop != _NONE && depth < _ROUNDS_DEEP; depth++)", "loop != _NONE; depth++)", suite_name='codegen')
