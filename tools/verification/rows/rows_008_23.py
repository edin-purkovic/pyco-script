# tools/verification/rows/rows_008_23.py - 008/06-6's rows (plans/008-speed 06 W14): a float's register worked on as two
# lanes, and a frame's counted slots asked together at its return.
LANES, VM = 'pyco-script/src/core/lanes.h', 'pyco-script/src/vm/vm.cpp'
row("LAN1 a negation that turns the lane above too (008/06 W14)", LANES,
    "^ bits_t{0x80000000u, 0});", "^ bits_t{0x80000000u, 0x80000000u});", suite_name='core')
row("LAN2 a division by the 0.0 above (008/06 W14)", LANES,
    "floats_t{1.0f, 1.0f}, 0, 2)", "floats_t{1.0f, 1.0f}, 0, 1)", suite_name='core')
row("LAN3 a dot of a vector's first component with each (008/06 W14)", LANES,
    "sum = sum + _component(first, component) * _component(second, component);", "sum = sum + _component(first, 0) * _component(second, component);", suite_name='core')
row("LAN4 a distance with no root (008/06 W14)", LANES,
    "return square_root(whole(sum));", "return whole(sum);", suite_name='core')
row("LAN5 a scale by the register above its own (008/06 W14)", VM,
    "_float32_in(&registers[static_cast<uint8_t>(second)])", "_float32_in(&registers[static_cast<uint8_t>(second)] - 1)", suite_name='codegen')
row("WLK1 a frame's last counted slot not asked (008/06 W14)", VM,
    "            for (uint32_t at = 0; at < callee.counted_bytes; at += 8)\n            {\n                held |=", "            for (uint32_t at = 0; at + 8 < callee.counted_bytes; at += 8)\n            {\n                held |=", suite_name='vm')
