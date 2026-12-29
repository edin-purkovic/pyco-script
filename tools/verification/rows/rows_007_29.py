# tools/verification/rows/rows_007_29.py - 007/06-3's rows: an entry's work budget, one inside another, a batch's elements, what a host makes, reads far apart, and the place and the message of its end.
row("WBG1 a charge past the work budget never refused (_worked)", 'pyco-script/src/vm/vm.cpp',
    "            return counter->work <= counter->work_budget;\n", "            return counter->work <= counter->work_budget || true;\n", suite_name='api')
row("WBG2 an inner entry's work not counted on in the outer's", 'pyco-script/src/api/entry_calls.cpp',
    "            outer->work = counter.work;\n", "            outer->work = counter.work > 0 ? outer->work : 0;\n", suite_name='api')
row("WBG3 an inner entry with a budget of its own counted from the outer's work", 'pyco-script/src/api/entry_calls.cpp',
    "vm::entry_counter(budgets->own_work != 0 ? 0 : outer->work,", "vm::entry_counter(outer == nullptr ? 0 : outer->work,", suite_name='api')
row("WBG4 a batch's next element charged nothing before it starts", 'pyco-script/src/vm/vm.cpp',
    "            PYCO_SCRIPT_VM_ENTERED(stopped, frame->function)\n", "", suite_name='api')
row("WBG5 a batch's next element's first stretch not counted", 'pyco-script/src/vm/vm.cpp',
    "                        pc = next;\n                        PYCO_SCRIPT_VM_ARRIVED\n", "                        pc = next;\n", suite_name='api')
row("WBG6 a trap by the work budget said to be one by the steps", 'pyco-script/src/api/entry_calls.cpp',
    "        budgets->worked_out = counter.work > counter.work_budget;\n", "        budgets->worked_out = counter.work > counter.work_budget && false;\n", suite_name='api')
row("WBG7 a program with no stretches entered with a work budget", 'pyco-script/src/api/entry_calls.cpp',
    "        const bool costed = budgets.work == 0 || bytecode::has_stretches(asked->program);\n", "        const bool costed = budgets.work == 0 || bytecode::has_stretches(asked->program) || true;\n", suite_name='api')
row("WBG8 a host's text made for the script charged no bytes", 'pyco-script/src/vm/vm.cpp',
    "            _owe(counter, counter->hosted ? size : 0, CHARGES.byte);\n            return block;\n", "            _owe(counter, counter->hosted && size == 0 ? 1 : 0, CHARGES.byte);\n            return block;\n", suite_name='api')
row("WBG9 what an entry leaves its host held by the counting allocator, which goes with the entry", 'pyco-script/src/vm/vm.cpp',
    ".kind = made_kind_t::record, .holds = true, .size = record, .program = context->program, .allocator = PYCO_SCRIPT_VM_RUN_ALLOCATOR}", ".kind = made_kind_t::record, .holds = true, .size = record, .program = context->program, .allocator = context->run_allocator}", suite_name='api')
row("WBG10 whose allocator the running entry has asked of the one that counts", 'pyco-script/src/api/api.h',
    "(machine.counter != nullptr ? machine.counter->inner : machine.run_allocator) == machine.allocator", "machine.run_allocator == machine.allocator", suite_name='api')
row("WBG11 an entry's return with no place in a program compiled for work budgets (ends_by_work)", 'pyco-script/src/bytecode/charges.cpp',
    "            case opcode_t::span_make:\n            case opcode_t::return_values:\n                return true;\n", "            case opcode_t::span_make:\n                return true;\n", suite_name='api')
row("WBG12 a large block freed still known by where it stood (_far_freed)", 'pyco-script/src/vm/vm.cpp',
    "                if (far->blocks[index - 1].from - reinterpret_cast<uintptr_t>(pointer) < bytes)\n", "                if (far->blocks[index - 1].from - reinterpret_cast<uintptr_t>(pointer) < bytes && false)\n", suite_name='vm')
row("WBG13 a page read far away not kept, so the next read of it is far too", 'pyco-script/src/vm/vm.cpp',
    "                *held = key;\n                counter->far_reads++;\n", "                counter->far_reads++;\n", suite_name='vm')
row("WBG15 what stands past a large block's end taken for its last page", 'pyco-script/src/vm/vm.cpp',
    "const uintptr_t end = page + FAR_PAGE < from + bytes ? page + FAR_PAGE : from + bytes;", "const uintptr_t end = page + FAR_PAGE;", suite_name='vm')
row("WBG16 a block of which a run sees more taken for another (AQ785)", 'pyco-script/src/vm/vm.cpp',
    "                    if (block < far->count)\n                    {\n                        const uintptr_t end =", "                    if (block < far->count && false)\n                    {\n                        const uintptr_t end =", suite_name='vm')
row("WBG14 a text form cut short by its budget not counted past it", 'pyco-script/src/vm/vm.cpp',
    "                    PYCO_SCRIPT_UNUSED(_worked(context, left + 1)); // the whole form costs more than is left, and past it the count says so\n", "", suite_name='generator')
