# tools/verification/rows/rows_008_25.py - 008/07-1's rows (plans/008-speed 06 W13): what a row over a whole array is
# charged, and when.
VM = 'pyco-script/src/vm/vm.cpp'
row("WHN1 an integer vector's element counted as one number (008/06 W13)", VM,
    "return uint64_t{elements.length} * (together ? 1 : components);", "return uint64_t{elements.length} * (together || components > 1 ? 1 : components);", suite_name='vm')
row("WHN2 a float vector's components counted one by one (008/06 W13)", VM,
    "return uint64_t{elements.length} * (together ? 1 : components);", "return uint64_t{elements.length} * (together && components == 1 ? 1 : components);", suite_name='vm')
row("WHN3 a whole row charged once it has filled (008/06 W13)", VM,
    """steps_of(_charge_whole_numbers(context, fills, elements), CHARGES.whole_number), bytecode::trap_t::budget_exhausted)
            if (fills)
            {
                return _whole_fill(context, registers, opcode, word, second, place, elements);
            }
""", """steps_of(_charge_whole_numbers(context, fills, elements), CHARGES.whole_number), fills ? _whole_fill(context, registers, opcode, word, second, place, elements) : bytecode::trap_t::budget_exhausted)
            if (fills)
            {
                return _whole_fill(context, registers, opcode, word, second, place, elements);
            }
""", suite_name='api')
