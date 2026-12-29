# tools/verification/rows/rows_007_31.py - 007/06-4's rows: `split` charged for each piece as it finds it (AQ787).
row("PCE1 a piece of `split`'s charged nothing", 'pyco-script/src/vm/vm.cpp',
    "                pieces++;\n                PYCO_SCRIPT_VM_ROUTINE_COUNT(charged, 1, CHARGES.piece, bytecode::trap_t::budget_exhausted)\n", "                pieces++;\n", suite_name='api')
row("PCE2 `split`'s pieces charged once it has them all", 'pyco-script/src/vm/vm.cpp',
    "                pieces++;\n                PYCO_SCRIPT_VM_ROUTINE_COUNT(charged, 1, CHARGES.piece, bytecode::trap_t::budget_exhausted)\n            }\n",
    "                pieces++;\n            }\n            PYCO_SCRIPT_VM_ROUTINE_COUNT(charged, pieces - 1, CHARGES.piece, bytecode::trap_t::budget_exhausted)\n", suite_name='api')
row("MTC1 a `match` constant by the arm it takes alone (AQ789)", 'pyco-script/src/semantic/patterns.cpp',
    "index < values.count && constant && !context.requires_constant; index++)", "index < values.count && constant && !context.requires_constant && false; index++)", suite_name='semantic')
row("TLC1 a call taken for a row that can't tell that a value is held (_tells_held)", 'pyco-script/src/codegen/allocation.cpp',
    "                return row.opcode != ir::opcode_t::store && row.opcode != ir::opcode_t::fixed_store &&", "                return row.opcode != ir::opcode_t::call && row.opcode != ir::opcode_t::store && row.opcode != ir::opcode_t::fixed_store &&", suite_name='api')
