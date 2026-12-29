# tools/verification/rows/rows_007_26.py - 007/07-7's rows: a literal that writes its default only for what it leaves out (AQ774), and a write into what another variable shares, which the drawn module now makes (AQ775), and a refused run with its own host (AQ777; SHR1 is 07-4's own, which its draw could not catch).
row("LIT1 a literal's place given its type's default always (_leaves_out_zeros)", 'pyco-script/src/ir/builder.cpp',
    "return held == given;", "return held == given && false;", suite_name='codegen')
row("LIT2 a default left out that isn't zero, zeroed", 'pyco-script/src/ir/builder.cpp',
    "return held == given;", "return held >= given;", suite_name='codegen')
row("WRT1 no array written by its elements alone (_draw_writing)", 'tests/generator/host_module.cpp',
    "const bool alone = (draw->by_elements >> parameter & 1) != 0;", "const bool alone = (draw->by_elements >> parameter & 1) != 0 && false;", suite_name='generator')
row("HST1 a refused run's host taken away again (_host)", 'tests/differential/refusals.cpp',
    ".host = input->host != nullptr ? input->host : pyco_script::test_host::shared()}", ".host = pyco_script::test_host::shared()}", suite_name='generator')
row("SHR1 an array's elements lent where another variable shares them (own_elements)", 'pyco-script/src/vm/vm.cpp',
    "bytecode::array_header_t *own = length == 0 ? nullptr : _unique(context, slot, element, length);", "bytecode::array_header_t *own = length == 0 ? nullptr : _array(_word_at(slot)); PYCO_SCRIPT_UNUSED(element);", suite_name='generator')
