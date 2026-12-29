// tests/c/alias.c - a host whose program and library are optimized as one (plans/007-boundary 08 Q2): it writes a table
// by the C header's structs, which alias_library.cpp reads, and writes, by pyco_script.h's. A compiler that takes the
// two for different memory keeps an old value of a member and gives a wrong sum: PYCO_SCRIPT_MAY_ALIAS tells it. Built
// with link-time optimization as C, and as C++ by alias_cpp.cpp, where clang was wrong without it.

#include <pyco-script/pyco_script_c.h>

#include <stdio.h>

#include "alias.h"

#define ROWS 200

int main(int count, char **arguments)
{
    pyco_script_field_row_t fields[ROWS];
    pyco_script_type_row_t row;
    uint32_t expected = 0;
    uint32_t gave;
    uint32_t again;
    uint32_t index;
    for (index = 0; index < ROWS; index++)
    {
        fields[index].name = arguments[0];
        fields[index].offset = index * (uint32_t)count;
        fields[index].size = 4;
        expected += fields[index].offset * 3 + 4;
    }
    row.fields = fields;
    row.field_count = ROWS;
    row.size = 7;
    gave = alias_sum(&row);
    fields[0].size = 9;
    row.field_count = 1;
    again = alias_sum(&row);
    if (gave != expected || again != 9 || row.size != 9)
    {
        printf("the sum is %u and not %u, the second %u and not 9, and the row holds %u and not 9\n", gave, expected, again, row.size);
        return 1;
    }
    return 0;
}
