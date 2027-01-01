# tools/verification/rows/rows_008_24.py - 008/06-7's rows (plans/008-speed 06 W15): an array's struct read where it
# stands.
FORWARDING = 'pyco-script/src/ir/forwarding.cpp'
row("STD1 a struct bound that one copy alone takes whole (008/06 W15)", FORWARDING,
    "(held.opcode == opcode_t::unpack_case || !_is_taken_whole(pass, *version));", "(held.opcode == opcode_t::unpack_case || !_is_taken_whole(pass, *version) || version->last != UINT32_MAX);", suite_name='ir')
row("STD2 a fixed array's struct always copied (008/06 W15)", FORWARDING,
    "(row.opcode == opcode_t::array_load_record || row.opcode == opcode_t::fixed_load_record)", "row.opcode == opcode_t::array_load_record", suite_name='ir')
row("STD3 a binding kept over a write of its array (008/06 W15)", FORWARDING,
    "const bool leaves = copy.last == instruction && !stands ? _may_read(pass, held, copy) : _leaves(pass, held, copy.place);",
    "const bool leaves = copy.last == instruction && !stands ? _may_read(pass, held, copy) : (_leaves(pass, held, copy.place) || opcode == opcode_t::array_load_record);", suite_name='ir')
row("STD4 a slot of two makers bound (008/06 W15)", FORWARDING,
    "return may && pass->makers.data[slot] == 1 && pass->home.data[slot] == block + 1;", "return may && (pass->makers.data[slot] == 1 || row.opcode != opcode_t::unpack_case) && pass->home.data[slot] == block + 1;", suite_name='ir')
row("STD5 a place moved again that a binding has named by where it stands (AQ841)", FORWARDING,
    "named.slot == slot ? _within(pass, place, named) : named;", "named.slot == slot || slot != UINT32_MAX ? _within(pass, place, named) : named;", suite_name='ir')
row("STD6 an element's root taken where what it is in isn't bound yet (AQ841)", FORWARDING,
    "            return pass->bound.root.data[at];\n", "            return pass->bound.root.data[at == UINT32_MAX ? at : slot];\n", suite_name='ir')
row("STD7 a slot made elsewhere that a new binding still reads in (AQ842)", FORWARDING,
    "pass->last.data[instruction - 1] > pass->held[found].copy;", "pass->last.data[instruction - 1] > UINT32_MAX - 1;", suite_name='ir')
row("STD8 a binding not read as far as a copy that is read past in it (AQ842)", FORWARDING,
    "                        _move(pass, pass->reads.data[copy.copy], copy.slot, copy.place);\n                        _read_until(pass, copy.place.slot, copy.last);\n",
    "                        _move(pass, pass->reads.data[copy.copy], copy.slot, copy.place);\n                        _read_until(pass, copy.place.slot, 0);\n", suite_name='ir')
row("STD9 a binding not read as far as another bound in it (AQ842)", FORWARDING,
    "                        _read_until(pass, copy.place.slot, copy.last);\n                        pass->bound.binding.data[copy.slot] = copy.copy;\n",
    "                        _read_until(pass, copy.place.slot, 0);\n                        pass->bound.binding.data[copy.slot] = copy.copy;\n", suite_name='ir')
