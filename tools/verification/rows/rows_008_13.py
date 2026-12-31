# tools/verification/rows/rows_008_13.py - 008/04-1's rows (plans/008-speed 04 U8, U9): a script's call of its host,
# what a line of C++'s types reads and gives a word at a time, and what is still held.
HEADER, BLOCK, VM, CALLS = 'pyco-script/pyco_script.h', 'pyco-script/src/bytecode/bytecode_verifier.cpp', 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/api/api_calls.cpp'
row("HST1 a small number given with no sign above it (008/04 U8)", HEADER,
    "if constexpr (KIND == value_type_t::int8 || KIND == value_type_t::int16 || KIND == value_type_t::int32)", "if constexpr (KIND == value_type_t::int8 && KIND == value_type_t::int16)", suite_name='api')
row("HST2 a small struct read as the handle beside it is (008/04 U8)", HEADER,
    "const bool itself = (given.scalars >> index & 1) != 0;", "const bool itself = (given.scalars >> index | 1) != 0;", suite_name='api')
row("HST3 a parameter past the 64th told by the bit of another (008/04 U8)", HEADER,
    "                else if (index < 64)\n", "                else if (index < 255)\n", suite_name='api')
row("HST4 a type that a name alone says held to no size (008/04 U8)", HEADER,
    "inline constexpr bool NAMED = scripted<type>;", "inline constexpr bool NAMED = scripted<type> && sizeof(type) == 0;", suite_name='api')
row("HST5 a result that is an enum's never held to its cases (008/04 U8)", BLOCK,
    "made.settled = made.settled && !(next[at].checked && next[at].writes &&", "made.settled = made.settled && !(next[at].checked && next[at].writes && next[at].result && !next[at].result &&", suite_name='api')
row("HST6 a function that left its second result out taken as whole (008/04 U8)", BLOCK,
    "made.all |= declared && at - parameters < 64 ?", "made.all |= declared && at - parameters < 1 ?", suite_name='api')
row("HST7 a struct of plain bytes copied with a byte that is no value (008/04 U8)", VM,
    "if (place->checked && !bytecode::settle_value(call->context->program, place->form, to))", "if (place->checked && place->counted && !bytecode::settle_value(call->context->program, place->form, to))", suite_name='api')
row("HST8 a text given twice, the first never let go (008/04 U9)", VM,
    "            _release_text(context, before);\n            call->given", "            PYCO_SCRIPT_UNUSED(before);\n            call->given", suite_name='api')
row("HST9 a text made for a result let go with the call's own (008/04 U9)", VM,
    "            context->made_count = stood; //", "            PYCO_SCRIPT_UNUSED(stood); //", suite_name='api')
row("HST10 an enum written over held to nothing (008/04 U8)", VM,
    "bool held = !place.writes || !place.checked ||", "bool held = !place.writes || !place.checked || place.record == bytecode::NO_RECORD ||", suite_name='api')
INLINING = 'pyco-script/src/ir/inlining.cpp'
row("ROM1 a body taken with more memory than a body may bring (008/03 T26, AQ833)", INLINING,
    "calls->bytes.data[callee] <= limits.bytes;", "calls->bytes.data[callee] <= 1024 * uint64_t{limits.bytes};", suite_name='api')
row("ROM2 a caller given as much memory as its bodies ask for (008/03 T26, AQ833)", INLINING,
    "limits.cyclic_bytes : limits.caller_bytes};", "limits.cyclic_bytes : 1024 * uint64_t{limits.caller_bytes}};", suite_name='codegen')
