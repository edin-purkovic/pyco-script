// vm/vm_compile_time.cpp - the compile-time VM (vm_compile_time.h, plans/006-abstraction 04 R25): vm.cpp built a
// second time with PYCO_SCRIPT_VM_COMPILE_TIME 1, which opens `namespace compile_time` inside `vm` and turns on the
// second list's forms, the charges of R24. Its archive member is `vm_compile_time.cpp.o`, named apart from the run's
// `vm.cpp.o`. It dispatches by the switch on every preset (its target's definitions, CMakeLists.txt).

#define PYCO_SCRIPT_VM_COMPILE_TIME 1

#include "vm_compile_time.h"

#include "vm.cpp"
