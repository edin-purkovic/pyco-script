// tests/c/alias_library.cpp - the library's side of alias.c: the row by pyco_script.h's own structs, as every function
// of src/api/c_header.cpp hands one on.

#include "alias.h"

#include <pyco-script/pyco_script.h>

static uint32_t _sum(pyco_script::type_row_t *row)
{
    uint32_t sum = 0;
    for (uint32_t index = 0; index < row->field_count; index++)
    {
        sum += row->fields[index].offset * 3 + row->fields[index].size;
    }
    row->size = sum;
    return sum;
}

uint32_t alias_sum(pyco_script_type_row_t *row)
{
    return _sum(reinterpret_cast<pyco_script::type_row_t *>(row));
}
