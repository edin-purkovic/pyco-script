# tools/verification/rows/rows_008_14.py - 008/04-2's rows (plans/008-speed 04 U11): what a handler no longer asks of
# a type, a register or an array at every run, and what it must ask still.
VM, SCALARS = 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/core/scalars.h'
row("LIN1 a sum past the largest int taken as one that fits (008/04 U11)", VM,
    "if (exact != static_cast<int32_t>(exact))", "if (exact < INT32_MIN)", suite_name='vm')
row("LIN2 an int read from memory with no sign above it (008/04 U11)", VM,
    "            int32_t value = 0;\n            memcpy(&value, at, sizeof(value));\n            return static_cast<uint64_t>(static_cast<int64_t>(value));\n", "            int32_t value = 0;\n            memcpy(&value, at, sizeof(value));\n            return static_cast<uint32_t>(value);\n", suite_name='vm')
row("LIN3 an int written over the field after it too (008/04 U11)", VM,
    "                memcpy(at, &bits, 4);\n                return;\n", "                memcpy(at, &bits, 8);\n                return;\n", suite_name='vm')
row("LIN8 a float read from memory as an int is (008/04 U11)", VM,
    "            uint32_t value = 0;\n            memcpy(&value, at, sizeof(value));\n            return value;\n        }\n\n        // A field's bits,", "            int32_t value = 0;\n            memcpy(&value, at, sizeof(value));\n            return static_cast<uint64_t>(static_cast<int64_t>(value));\n        }\n\n        // A field's bits,", suite_name='api')
row("LIN4 an array that another holds too written in place (008/04 U11)", VM,
    "if (header != nullptr && _is_own(header) && (!grows ||", "if (header != nullptr && header->owner == nullptr && (!grows ||", suite_name='vm')
row("LIN5 an array that is a part of another written as its own (008/04 U11)", VM,
    "if (header != nullptr && _is_own(header) && (!grows ||", "if (header != nullptr && _held_alone(&header->count) && (!grows ||", suite_name='vm')
row("LIN6 an element pushed past an array's room (008/04 U11)", VM,
    "(!grows || header->capacity >= room)) [[likely]]", "(!grows || header->capacity + 1 >= room)) [[likely]]", suite_name='vm')
row("LIN7 a product of int64s whose signs stand in its high half (008/04 U11)", SCALARS,
    "uint64_t high = product.high - (static_cast<uint64_t>(first >> 63) & static_cast<uint64_t>(second)) -", "uint64_t high = product.high - (static_cast<uint64_t>(first >> 63) & static_cast<uint64_t>(first)) -", suite_name='core')
row("ARG1 a scalar made from nothing whose first byte alone is 0 (AQ834)", "pyco-script/pyco_script.h",
    "        uint64_t uint64;\n        bool boolean;\n", "        bool boolean;\n        uint64_t uint64;\n", suite_name='api')
row("LIN9 an element of an array that another holds too lent for writing in place (008/04 U11)", VM,
    "if (index < _array_length(held) && _is_own(_array(held))) [[likely]]", "if (index < _array_length(held) && _array(held)->owner == nullptr) [[likely]]", suite_name='vm')
row("OWN1 an element pushed in place into an array that another holds too (008/04 U11)", "pyco-script/src/vm/vm.cpp",
    "if (held != 0 && _is_own(_array(held)) && ", "if (held != 0 && ", suite_name='vm')
row("OWN2 an element stored in place in an array that another holds too (008/04 U11)", "pyco-script/src/vm/vm.cpp",
    "        if (_is_own(_array(held))) [[likely]]", "        if (_array(held)->length != 0) [[likely]]", suite_name='vm')
