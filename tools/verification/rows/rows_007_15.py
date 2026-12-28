# tools/verification/rows/rows_007_15.py - 007/04-2's rows: what a batch may hold for each element, and the typed line.
VM = "pyco-script/src/vm/vm.cpp"
ENC = "pyco-script/src/api/entry_calls.cpp"
HDR = "pyco-script/pyco_script.h"
row("HLD1 the results' array left as its allocator gave it (_take_values)", VM,
    "                    if (batch != nullptr)\n                    {\n                        memset(kept, 0,", "                    if (batch != nullptr && batch->count == 0)\n                    {\n                        memset(kept, 0,", suite_name="api")
row("HLD2 what the element before had of its own never given back (_take_element)", VM,
    "            _release_made(context, context->made[row.line]);\n            if (row.kind == batch_kind_t::text)", "            if (row.kind == batch_kind_t::text)", suite_name="api")
row("HLD3 a text's string on the list beside its place (_own_text)", VM,
    "            context->made_count = stood;\n", "            context->made_count = stood == UINT32_MAX ? stood : context->made_count;\n", suite_name="api")
row("HLD4 what is lent as the host's own taken unread with something on the list (_held)", VM,
    "            bool owned = context->made_count == 0;\n", "            bool owned = lone == 0;\n", suite_name="api")
row("HLD5 what an entry's first element reaches held alone (is_reached)", VM,
    "index < elements.count && kept && !reach.found; index++)", "index < (elements.count > 0 ? 1 : 0) && kept && !reach.found; index++)", suite_name="api")
row("HLD6 the results of the elements that are done given back after a trap (_end_entry)", VM,
    "(ran == ran_t::returned || (entry.batch != nullptr && entry.batch->element > 0) ? entry.kept : 0)", "(ran == ran_t::returned ? entry.kept : 0)", suite_name="api")
row("HLD7 another program's value taken past the first element (_is_elements)", VM,
    "(row.record == bytecode::NO_RECORD || !is_anothers(", "(row.record != UINT32_MAX - 1 || !is_anothers(", suite_name="api")
row("HLD8 a text's bytes taken unread past the first element (_is_elements)", VM,
    "return (text.data != nullptr || text.length == 0) && core::valid_utf8_length(text.data, text.length) == text.length;", "return text.data != nullptr || text.length == 0;", suite_name="api")
row("CNT1 an `each` longer than the first taken (run_counted)", ENC,
    "(values[index].count == values[first].count && ", "(values[index].count >= values[first].count && ", suite_name="api")
row("EAC1 an `each` of structs with an `owned_t` lent as what the context holds (of_each)", HDR,
    "                kind = KIND<plain> == argument_kind_t::owned ? argument_kind_t::owned : kind;\n", "", suite_name="api")
row("EAC2 where an `each` of results begins taken for each of its parts (put)", HDR,
    "places[index].address = results.first != nullptr ? places[index].address : nullptr;", "places[index].address = results.first;", suite_name="api")
row("PLN1 a step past the budget in the short turn (_next_plainly)", VM,
    "context->steps >= batch->budget ||", "context->steps > batch->budget ||", suite_name="api")
row("PLN2 a signed scalar's bits left without their sign (_make_rows)", VM,
    "bytecode::is_signed(place.type) ? static_cast<uint8_t>(64 - 8 * row.size) : uint8_t{0};", "bytecode::is_signed(place.type) && row.size == 0 ? uint8_t{1} : uint8_t{0};", suite_name="api")
row("PLN3 the frame's memory taken where it stood though it stands elsewhere (_next_plainly)", VM,
    "const bool stands = batch->memory == 0 || (", "const bool stands = batch->memory != 1 || (", suite_name="api")
row("PLN4 a word on the list taken for the host's own by the few compares (_is_certain)", VM,
    "                    certain = met == 0;\n", "                    certain = met < 100;\n", suite_name="api")
row("TXT2 an element's own string made as a host's function makes one, which moves the stacks (AQ734, _own_text)", VM,
    "            bool made = _make_text(context, text.data, text.length, &word);\n", "            bool made = make_string(context, text.data, text.length, &word);\n", suite_name="api")
row("CNT2 a batch whose values have no count taken for one of what stands past them (AQ735, run_counted)", ENC,
    "        bool held = plain != nullptr && first < count;\n", "        bool held = plain != nullptr;\n", suite_name="api")
