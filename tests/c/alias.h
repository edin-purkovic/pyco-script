#ifndef PYCO_SCRIPT_TESTS_ALIAS_H
#define PYCO_SCRIPT_TESTS_ALIAS_H
// tests/c/alias.h - what alias.c asks of alias_library.cpp, which stands for the library.

#include <pyco-script/pyco_script_c.h>

#ifdef __cplusplus
extern "C"
{
#endif

    // The sum of each field's `offset * 3 + size`, which it writes to `row->size` too.
    uint32_t alias_sum(pyco_script_type_row_t *row);

#ifdef __cplusplus
}
#endif

#endif // PYCO_SCRIPT_TESTS_ALIAS_H
