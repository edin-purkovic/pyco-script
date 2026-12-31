# The dependency check: run as
#   cmake -DNM=<nm> -DARCHIVE=<libpyco_script.a> -DMODULES=<core;source;...> -DSANITIZE=<ON|OFF> -DCOVERAGE=<ON|OFF>
#         -DFUZZ=<ON|OFF> -DMACHO=<ON|OFF> -P pyco_script_dependency_check.cmake
# where MODULES is the library's modules, PYCO_SCRIPT_MODULES, passed whole as the layering check's is (no
# COMMAND_EXPAND_LISTS, which split AQ45's list), and MACHO says the archive holds Mach-O objects, whose symbols carry
# one extra leading underscore.
#
# Embedding Pyco Script costs one static library with no dependencies (roadmap D8): no C++ standard library, no
# exceptions, no RTTI, nothing but the C functions listed below. This reads every symbol the archive needs and does not
# define itself, and fails when one is outside that list, so a stray `new`, a `std::` call or a `throw` breaks the build
# where it is written.

if(NOT NM OR NOT ARCHIVE OR NOT MODULES)
    message(FATAL_ERROR "pyco_script_dependency_check.cmake needs -DNM=<nm>, -DARCHIVE=<archive> and -DMODULES=<modules>")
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
    message(FATAL_ERROR "pyco_script dependency check: `${NM} -g ${ARCHIVE}` failed (${result}): ${errors}")
endif()

# Undefined symbols the library may use, after the one leading underscore Mach-O adds is removed. memcpy and its kin
# are what the compiler emits for copies, and memchr is how the source registry finds line endings (003/01): all of
# <string.h>, which every libc has; fprintf and the stderr stream report a failed PYCO_SCRIPT_ASSERT; malloc, realloc
# and free back the heap allocator (002/02); the rest are the compiler's own stack and string helpers on Darwin.
set(allowed
    memcpy memmove memset memcmp memchr bzero __bzero memset_pattern16
    fprintf stderr __stderrp
    malloc realloc free
    __chkstk_darwin __stack_chk_fail __stack_chk_guard)
# Prefixes that always fail, needed or defined, whatever the allowlist says: the C++ standard library (_ZSt, _ZNSt,
# _ZNKSt), operator new and delete (_Znw, _Zna, _Zdl, _Zda), exceptions (__cxa_, __gxx_personality, _Unwind_) and RTTI
# or virtual tables (_ZTI, _ZTS, _ZTV). These read a symbol's owner, at its start, which the Itanium ABI never writes
# as a substitution, and any use of what they name is a needed symbol of its own that starts so, so a mangled name
# serves; the namespaces below are found anywhere in a name, and are read demangled (AQ46).
set(forbidden_pattern "^(_ZSt|_ZNSt|_ZNKSt|_Znw|_Zna|_Zdl|_Zda|__cxa_|__gxx_personality|_Unwind_|_ZTI|_ZTS|_ZTV)")
# Every namespace under pyco_script, anywhere in a name, needed or defined, is one of the library's modules, or `typed`,
# the public header's own, two of whose functions the library defines for its lines (plans/008-speed 04 U8): the library
# never holds a test oracle, the generator, the fuzzer or any other test library (plans/003 06 R10, 07 R10, 10 R1,
# AQ49), and a test library added later is refused with no list to keep. Matched in demangled names (`nm -C`): a
# second `pyco_script` in one mangled name is a substitution, so `pyco_script::ir::planted(pyco_script::test::probe_t
# *)` is `_ZN11pyco_script2ir7plantedEPNS_4test7probe_tE`, with no `11pyco_script4test` in it (AQ46, as AQ43 found for
# the runner's check).
set(namespace_pattern "pyco_script::[A-Za-z_][A-Za-z0-9_]*::")
# The sanitizer runtime, allowed only where the sanitizers are built in; the profile runtime, only in the coverage
# preset (plans/003 10 R5).
set(sanitizer_pattern "^(__asan_|__ubsan_|__sanitizer_|__lsan_)")
set(coverage_pattern "^__llvm_profile_")
# The compiler's coverage callbacks, which the fuzzer's library defines (tests/fuzzer/callbacks.cpp), and on Mach-O the
# bounds of the counters' and the PC table's sections, which the linker makes, needed only in the fuzz preset
# (plans/003 10 R16): checked before the sanitizers' pattern, which the callbacks would match too. Defined, on any
# preset, they are refused: the callbacks are the test's, and in an embedder's binary they would clash with its own
# fuzzer's (AQ49).
set(fuzz_pattern "^(__sanitizer_cov_|section\\$(start|end)\\$__DATA\\$__sancov_(cntrs|pcs)$)")
# What a member defines is the library's own, in namespace pyco_script, read from the mangled name (a template
# function's demangled name begins with its return type): `_ZN11pyco_script`, and the forms that nest it, a local
# static's `_ZZN11pyco_script`, a guard's `_ZGVZN11pyco_script`, a const member's `_ZNK11pyco_script`. A test library
# outside pyco_script, as the benchmarks' `benchmarks` is, defines names outside it (AQ49). Besides, the sanitizer
# instruments each object with a definition of its own where the sanitizers are built in, and the profile runtime's
# records where coverage is. The C header's functions, which src/api/c_header.cpp alone defines, are C's, with no
# namespace but the name's own beginning (plans/007-boundary 08).
set(owned_pattern "^(_Z[A-Z]*NK?11pyco_script|pyco_script_[a-z])")
# ASan's `___asan_globals_registered`, three underscores in C.
set(sanitizer_defined_pattern "^_*__asan_")
set(coverage_defined_pattern "^(__covrec_|__profc_|__profd_|__llvm_)")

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
    # nm names each archive member as `libpyco_script.a(file.o):` before its symbols.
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
    elseif(NOT type MATCHES "^[Uwv]$" AND symbol MATCHES "${fuzz_pattern}")
        list(APPEND violations "${member} ${symbol} (defined: the fuzzer's own, which the library never holds)")
    elseif(NOT type MATCHES "^[Uwv]$" AND NOT symbol MATCHES "${owned_pattern}"
           AND NOT (SANITIZE AND symbol MATCHES "${sanitizer_defined_pattern}") AND NOT (COVERAGE AND symbol MATCHES "${coverage_defined_pattern}"))
        list(APPEND violations "${member} ${symbol} (defined, and not in namespace pyco_script)")
    # `U` is undefined. GNU nm marks a weak undefined symbol `w` or `v` (a weak defined one is `W` or `V`), and a weak
    # reference is still a dependency: counted as defined, it would pass unchecked. MATCHES is case-sensitive.
    elseif(type MATCHES "^[Uwv]$")
        list(APPEND needed "${member}|${symbol}")
    else()
        list(APPEND defined "${symbol}")
    endif()
endforeach()

# The namespaces under pyco_script, in every symbol's demangled name. Brackets (`[abi:...]`) and `;` swapped first, so
# each line is one list element.
execute_process(
    COMMAND "${NM}" -g -C "${ARCHIVE}"
    OUTPUT_VARIABLE demangled
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script dependency check: `${NM} -g -C ${ARCHIVE}` failed (${result}): ${errors}")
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
    else()
        string(REGEX MATCHALL "${namespace_pattern}" found "${stripped}")
        foreach(name IN LISTS found)
            string(REGEX REPLACE "^pyco_script::(.*)::$" "\\1" name "${name}")
            if(NOT name IN_LIST MODULES AND NOT name STREQUAL "typed")
                list(APPEND violations "${member} ${stripped} (pyco_script::${name}, no module of the library's: a test's, which the library never holds)")
                break()
            endif()
        endforeach()
    endif()
endforeach()

# The library's old namespace (plans/004 R1, R5), which a host may hold: no symbol of the archive names it anywhere,
# defined or needed, external or local, read demangled from `nm -C`'s every symbol. The mangled name would not serve: a
# namespace-scope operator's is the namespace then letters (`plE`), a local static's nests it under `_ZZ`, and a
# template argument in it is a substitution or sits in a name of the new namespace. The pattern writes the old name with
# one letter in brackets, so the name check (pyco_script_name_check.cmake) does not refuse this file.
execute_process(
    COMMAND "${NM}" -C "${ARCHIVE}"
    OUTPUT_VARIABLE every_symbol
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script dependency check: `${NM} -C ${ARCHIVE}` failed (${result}): ${errors}")
endif()
string(REPLACE "[" "(" every_symbol "${every_symbol}")
string(REPLACE "]" ")" every_symbol "${every_symbol}")
string(REPLACE ";" "," every_symbol "${every_symbol}")
string(REPLACE "\n" ";" every_symbol_lines "${every_symbol}")
set(member "")
foreach(line IN LISTS every_symbol_lines)
    string(STRIP "${line}" stripped)
    if(stripped MATCHES "\\.o\\)?:$")
        set(member "${stripped}")
    elseif(" ${stripped}" MATCHES "[^A-Za-z0-9_]pyc[o]::")
        list(APPEND violations "${member} ${stripped} (the library's old namespace, which a host may hold: plans/004 R1)")
    endif()
endforeach()

foreach(entry IN LISTS needed)
    string(REGEX MATCH "^(.*)\\|(.*)$" ignored "${entry}")
    set(member "${CMAKE_MATCH_1}")
    set(symbol "${CMAKE_MATCH_2}")
    if(symbol IN_LIST defined OR symbol IN_LIST allowed)
        continue()
    endif()
    if(symbol MATCHES "${fuzz_pattern}")
        if(FUZZ)
            continue()
        endif()
    elseif(SANITIZE AND symbol MATCHES "${sanitizer_pattern}")
        continue()
    endif()
    if(COVERAGE AND symbol MATCHES "${coverage_pattern}")
        continue()
    endif()
    list(APPEND violations "${member} ${symbol}")
endforeach()

if(violations)
    list(JOIN violations "\n  " report)
    message(FATAL_ERROR "pyco_script dependency check: libpyco_script.a needs symbols outside its allowlist "
                        "(cmake/pyco_script_dependency_check.cmake):\n  ${report}")
endif()
message(STATUS "pyco_script dependency check: every symbol ${ARCHIVE} needs from outside is allowed")
