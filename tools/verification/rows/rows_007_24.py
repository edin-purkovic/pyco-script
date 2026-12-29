# tools/verification/rows/rows_007_24.py - 007/07-5's rows: what a host's walk over any program catches (tests/differential/host_walk.h).
row("WLK1 a value of another program's taken (_is_its_own), by the drawn programs", 'pyco-script/src/api/entry_calls.cpp',
    "return !anothers;", "return !anothers || true;", suite_name='generator')
row("WLK2 the same, by the examples", 'pyco-script/src/api/entry_calls.cpp',
    "return !anothers;", "return !anothers || true;", suite_name='spec')
row("WLK3 a byte its type has none for taken (_is_right)", 'pyco-script/src/api/entry_calls.cpp',
    "bool right = !place.checked || bytecode::value_holds(asked->program, place.form, at);", "bool right = !place.checked || bytecode::value_holds(asked->program, place.form, at) || true;", suite_name='generator')
row("WLK4 the walk that compares nothing given or written", 'tests/differential/host_walk.cpp',
    "if (!_same_lent(walk, place, lents[index], 0))", "if (!_same_lent(walk, place, lents[index], 0) && false)", suite_name='generator')
