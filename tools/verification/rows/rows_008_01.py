# tools/verification/rows/rows_008_01.py - 008/01-1's rows: six things that no test caught when an older row undid them
# (AQ799 to AQ801), each with the case written for it, and the two places where the tracking allocator fills (AQ800).
row("INB1 an inner entry's own budget counted from the outer's work (AQ799)", 'pyco-script/src/api/entry_calls.cpp',
    "vm::entry_counter(budgets->own_work != 0 ? 0 : outer->work,", "vm::entry_counter(outer == nullptr ? 0 : outer->work,", suite_name='api')
row("FAR1 a page past a large block's end told as the block's (AQ799)", 'pyco-script/src/vm/vm.cpp',
    "const uintptr_t end = page + FAR_PAGE < from + bytes ? page + FAR_PAGE : from + bytes;", "const uintptr_t end = page + FAR_PAGE;", suite_name='vm')
row("FAR2 a page seen in part never told again for the rest of it (AQ799)", 'pyco-script/src/vm/vm.cpp',
    "                if (block < far->count)\n                {\n                    const uintptr_t end =", "                if (block < far->count && false)\n                {\n                    const uintptr_t end =", suite_name='vm')
row("PTW1 a twin its pressure function kept from running read as one that returned (AQ800)", 'tests/generator/oracle.cpp',
    "&& !report->pressure_limited && report->trap != named", "&& report->trap != named", suite_name='generator')
row("KPT1 the results' array left as its allocator gave it (AQ800)", 'pyco-script/src/vm/vm.cpp',
    "if (batch != nullptr)\n                    {\n                        memset(kept, 0,", "if (batch != nullptr && batch->count == 0)\n                    {\n                        memset(kept, 0,", suite_name='api')
row("STD1 the frame's memory taken where it stood though it stands elsewhere (AQ801)", 'pyco-script/src/vm/vm.cpp',
    "const bool stands = batch->memory == 0 || (", "const bool stands = batch->memory != 1 || (", suite_name='api')
row("FIL1 a new block left with zeros (AQ800)", 'pyco-script/src/core/tracking_allocator.cpp',
    "            memset(block, _NEW_FILL, size);\n", "            memset(block, 0, size);\n", suite_name='core')
row("FIL2 what a growth adds left as it stood (AQ800)", 'pyco-script/src/core/tracking_allocator.cpp',
    "            if (new_size > old_size)\n            {\n                memset(", "            if (new_size > old_size && false)\n            {\n                memset(", suite_name='core')
