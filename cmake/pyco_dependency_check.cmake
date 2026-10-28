# The dependency check: run as
#   cmake -DNM=<nm> -DARCHIVE=<libpyco.a> -DSANITIZE=<ON|OFF> -DCOVERAGE=<ON|OFF> -DMACHO=<ON|OFF>
#         -P pyco_dependency_check.cmake
# where MACHO says the archive holds Mach-O objects, whose symbols carry one extra leading underscore.
#
# Embedding Pyco costs one static library with no dependencies (roadmap D8): no C++ standard library, no exceptions,
# no RTTI, nothing but the C functions listed below. This reads every symbol the archive needs and does not define
# itself, and fails when one is outside that list, so a stray `new`, a `std::` call or a `throw` breaks the build where
# it is written.

if(NOT NM OR NOT ARCHIVE)
    message(FATAL_ERROR "pyco_dependency_check.cmake needs -DNM=<nm> and -DARCHIVE=<archive>")
endif()

# `nm -g` lists every external symbol of every member: `address type name` for one a member defines, `U name` for one
# it needs. A symbol one member needs and another defines is the library's own, so only what no member defines is a
# dependency.
execute_process(
    COMMAND "${NM}" -g "${ARCHIVE}"
    OUTPUT_VARIABLE listing
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco dependency check: `${NM} -g ${ARCHIVE}` failed (${result}): ${errors}")
endif()

# Undefined symbols the library may use, after the one leading underscore Mach-O adds is removed. memcpy and its kin
# are what the compiler emits for copies, and memchr is how the source registry finds line endings (003/01): all of
# <string.h>, which every libc has; fprintf and the stderr stream report a failed PYCO_ASSERT; malloc, realloc and free
# back the heap allocator (002/02); the rest are the compiler's own stack and string helpers on Darwin.
set(allowed
    memcpy memmove memset memcmp memchr bzero __bzero memset_pattern16
    fprintf stderr __stderrp
    malloc realloc free
    __chkstk_darwin __stack_chk_fail __stack_chk_guard)
# Prefixes that always fail, needed or defined, whatever the allowlist says: the C++ standard library (_ZSt, _ZNSt,
# _ZNKSt), operator new and delete (_Znw, _Zna, _Zdl, _Zda), exceptions (__cxa_, __gxx_personality, _Unwind_) and RTTI
# or virtual tables (_ZTI, _ZTS, _ZTV). These read a symbol's owner, at its start, which the Itanium ABI never writes
# as a substitution, and any use of what they name is a needed symbol of its own that starts so, so a mangled name
# serves; the tests' namespaces below are found anywhere in a name, and are read demangled (AQ46).
set(forbidden_pattern "^(_ZSt|_ZNSt|_ZNKSt|_Znw|_Zna|_Zdl|_Zda|__cxa_|__gxx_personality|_Unwind_|_ZTI|_ZTS|_ZTV)")
# The tests' own namespaces, pyco::test, the IR interpreter's pyco::interpreter, the bytecode evaluator's
# pyco::evaluator, the differential library's and the program generator's, anywhere in a name, needed or defined: the
# library never holds a test oracle or the generator (plans/003 06 R10, 07 R10, 10 R1). Matched in demangled names
# (`nm -C`): a second `pyco` in one mangled name is a substitution, so `pyco::ir::planted(pyco::test::probe_t *)` is
# `_ZN4pyco2ir7plantedEPNS_4test7probe_tE`, with no `4pyco4test` in it (AQ46, as AQ43 found for the runner's check).
set(tests_pattern "pyco::(test|interpreter|evaluator|differential|generator)::")
# The sanitizer runtime, allowed only where the sanitizers are built in; the profile runtime, only in the coverage
# preset (plans/003 10 R5).
set(sanitizer_pattern "^(__asan_|__ubsan_|__sanitizer_|__lsan_)")
set(coverage_pattern "^__llvm_profile_")

string(REPLACE "\n" ";" lines "${listing}")
set(defined "")
set(needed "")
set(violations "")
set(member "")
foreach(line IN LISTS lines)
    string(STRIP "${line}" stripped)
    if(stripped STREQUAL "")
        continue()
    endif()
    # nm names each archive member as `libpyco.a(file.o):` before its symbols.
    if(stripped MATCHES ":$")
        set(member "${stripped}")
        continue()
    endif()
    if(NOT stripped MATCHES "^([0-9a-fA-F]+[ \t]+)?([A-Za-z])[ \t]+(.+)$")
        continue()
    endif()
    set(type "${CMAKE_MATCH_2}")
    set(symbol "${CMAKE_MATCH_3}")
    if(MACHO)
        # Exactly one underscore: string(REGEX REPLACE "^_" ...) would match again at each new start and strip them all.
        string(REGEX REPLACE "^_(.*)$" "\\1" symbol "${symbol}")
    endif()
    if(symbol MATCHES "${forbidden_pattern}")
        list(APPEND violations "${member} ${symbol} (forbidden)")
    # `U` is undefined. GNU nm marks a weak undefined symbol `w` or `v` (a weak defined one is `W` or `V`), and a weak
    # reference is still a dependency: counted as defined, it would pass unchecked. MATCHES is case-sensitive.
    elseif(type MATCHES "^[Uwv]$")
        list(APPEND needed "${member}|${symbol}")
    else()
        list(APPEND defined "${symbol}")
    endif()
endforeach()

# The tests' namespaces, in every symbol's demangled name. Brackets (`[abi:...]`) and `;` swapped first, so each line
# is one list element.
execute_process(
    COMMAND "${NM}" -g -C "${ARCHIVE}"
    OUTPUT_VARIABLE demangled
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco dependency check: `${NM} -g -C ${ARCHIVE}` failed (${result}): ${errors}")
endif()
string(REPLACE "[" "(" demangled "${demangled}")
string(REPLACE "]" ")" demangled "${demangled}")
string(REPLACE ";" "," demangled "${demangled}")
string(REPLACE "\n" ";" demangled_lines "${demangled}")
set(member "")
foreach(line IN LISTS demangled_lines)
    string(STRIP "${line}" stripped)
    if(stripped MATCHES "\\.o\\)?:$")
        set(member "${stripped}")
    elseif(stripped MATCHES "${tests_pattern}")
        list(APPEND violations "${member} ${stripped} (a test's, which the library never holds)")
    endif()
endforeach()

foreach(entry IN LISTS needed)
    string(REGEX MATCH "^(.*)\\|(.*)$" ignored "${entry}")
    set(member "${CMAKE_MATCH_1}")
    set(symbol "${CMAKE_MATCH_2}")
    if(symbol IN_LIST defined OR symbol IN_LIST allowed)
        continue()
    endif()
    if(SANITIZE AND symbol MATCHES "${sanitizer_pattern}")
        continue()
    endif()
    if(COVERAGE AND symbol MATCHES "${coverage_pattern}")
        continue()
    endif()
    list(APPEND violations "${member} ${symbol}")
endforeach()

if(violations)
    list(JOIN violations "\n  " report)
    message(FATAL_ERROR "pyco dependency check: libpyco.a needs symbols outside its allowlist "
                        "(cmake/pyco_dependency_check.cmake):\n  ${report}")
endif()
message(STATUS "pyco dependency check: every symbol ${ARCHIVE} needs from outside is allowed")
