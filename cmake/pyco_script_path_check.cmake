# Holds that a built library names no directory of the machine that built it (AQ759): a host that ships the library
# would ship its developer's folder, and two builds of one source at two places would differ.
#
#   cmake -DLIBRARY=<the archive> -DROOT=<the source tree> -DCONTROL=<a file that names it>
#         -P pyco_script_path_check.cmake
#
# It fails when ROOT stands in any text of LIBRARY, and when it stands in none of CONTROL, a test's program, whose own
# failures name its files whole: so a check that can't see a path is never a pass.

foreach(needed IN ITEMS LIBRARY ROOT CONTROL)
    if(NOT ${needed})
        message(FATAL_ERROR "pyco_script_path_check.cmake needs -D${needed}")
    endif()
endforeach()
string(REGEX REPLACE "([][+.*()^$?|\\\\{}])" "\\\\\\1" pattern "${ROOT}")
file(STRINGS "${CONTROL}" seen LIMIT_COUNT 1 REGEX "${pattern}")
if(NOT seen)
    message(FATAL_ERROR "${ROOT} was not found in ${CONTROL}, which names it, so nothing was checked")
endif()
file(STRINGS "${LIBRARY}" found LIMIT_COUNT 5 REGEX "${pattern}")
if(found)
    message(FATAL_ERROR "${LIBRARY} names the directory it was built from:\n${found}")
endif()
message(STATUS "${LIBRARY} names no directory of the machine that built it")
