# The dependency check: run as
#   cmake -DNM=<nm> -DARCHIVE=<libpyco.a> -DSANITIZE=<ON|OFF> -DMACHO=<ON|OFF> -P pyco_dependency_check.cmake
# where MACHO says the archive holds Mach-O objects, whose symbols carry one extra leading underscore.
#
# Embedding Pyco costs one static library with no dependencies (roadmap D8): no C++ standard library, no exceptions,
# no RTTI, nothing but the C functions listed below. This reads every symbol the archive leaves undefined and fails
# when one is outside that list, so a stray `new`, a `std::` call or a `throw` breaks the build where it is written.

if(NOT NM OR NOT ARCHIVE)
    message(FATAL_ERROR "pyco_dependency_check.cmake needs -DNM=<nm> and -DARCHIVE=<archive>")
endif()

execute_process(
    COMMAND "${NM}" -u "${ARCHIVE}"
    OUTPUT_VARIABLE listing
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco dependency check: `${NM} -u ${ARCHIVE}` failed (${result}): ${errors}")
endif()

# Undefined symbols the library may use, after the one leading underscore Mach-O adds is removed. memcpy and its kin
# are what the compiler emits for copies; fprintf and the stderr stream report a failed PYCO_ASSERT; malloc, realloc
# and free back the heap allocator (002/02); the rest are the compiler's own stack and string helpers on Darwin.
set(allowed
    memcpy memmove memset memcmp bzero __bzero memset_pattern16
    fprintf stderr __stderrp
    malloc realloc free
    __chkstk_darwin __stack_chk_fail __stack_chk_guard)
# Prefixes that always fail, whatever the allowlist says: the C++ standard library (_ZSt, _ZNSt, _ZNKSt), operator new
# and delete (_Znw, _Zna, _Zdl, _Zda), exceptions (__cxa_, __gxx_personality, _Unwind_) and RTTI or virtual tables
# (_ZTI, _ZTS, _ZTV).
set(forbidden_pattern "^(_ZSt|_ZNSt|_ZNKSt|_Znw|_Zna|_Zdl|_Zda|__cxa_|__gxx_personality|_Unwind_|_ZTI|_ZTS|_ZTV)")
# The sanitizer runtime, allowed only where the sanitizers are built in.
set(sanitizer_pattern "^(__asan_|__ubsan_|__sanitizer_|__lsan_)")

string(REPLACE "\n" ";" lines "${listing}")
set(violations "")
set(member "")
foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    if(line STREQUAL "")
        continue()
    endif()
    # nm names each archive member as `libpyco.a(file.o):` before its symbols.
    if(line MATCHES ":$")
        set(member "${line}")
        continue()
    endif()
    # GNU and llvm nm print `U symbol`; Apple's nm prints the symbol alone.
    string(REGEX REPLACE "^U[ \t]+" "" symbol "${line}")
    if(MACHO)
        # Exactly one underscore: string(REGEX REPLACE "^_" ...) would match again at each new start and strip them all.
        string(REGEX REPLACE "^_(.*)$" "\\1" symbol "${symbol}")
    endif()
    if(symbol MATCHES "${forbidden_pattern}")
        list(APPEND violations "${member} ${symbol} (forbidden)")
    elseif(SANITIZE AND symbol MATCHES "${sanitizer_pattern}")
        continue()
    elseif(NOT symbol IN_LIST allowed)
        list(APPEND violations "${member} ${symbol}")
    endif()
endforeach()

if(violations)
    list(JOIN violations "\n  " report)
    message(FATAL_ERROR "pyco dependency check: libpyco.a needs symbols outside its allowlist "
                        "(cmake/pyco_dependency_check.cmake):\n  ${report}")
endif()
message(STATUS "pyco dependency check: every undefined symbol of ${ARCHIVE} is allowed")
