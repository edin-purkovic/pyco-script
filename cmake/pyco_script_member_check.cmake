# The member check: run as
#   cmake -DAR=<ar> -DARCHIVE=<libpyco_script.a> -P pyco_script_member_check.cmake
#
# Every member of libpyco_script.a has a name no other member has (plans/003 11 AQ40). A host that unpacks the archive
# to merge it into a library of its own (`ar x`) keeps one member of each name and loses the rest, against "one static
# library and one header", and tools that name objects by their file confuse two of one name (at 10-2 lldb named
# semantic/calls.cpp for a frame in api/calls.cpp). Each library source therefore has a name no other source shares,
# and this names every member that appears more than once.

if(NOT AR OR NOT ARCHIVE)
    message(FATAL_ERROR "pyco_script_member_check.cmake needs -DAR=<ar> and -DARCHIVE=<archive>")
endif()

execute_process(
    COMMAND "${AR}" t "${ARCHIVE}"
    OUTPUT_VARIABLE listing
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script member check: `${AR} t ${ARCHIVE}` failed (${result}): ${errors}")
endif()

string(REPLACE "\n" ";" members "${listing}")
# The archive's own symbol table, which ranlib adds, is no member of the library's.
list(FILTER members EXCLUDE REGEX "^(__\\.SYMDEF.*|/|//|)$")
set(seen "")
set(report "")
set(count 0)
foreach(member IN LISTS members)
    if(member IN_LIST seen)
        string(APPEND report "\n  ${member}")
        math(EXPR count "${count} + 1")
    else()
        list(APPEND seen "${member}")
    endif()
endforeach()

if(count GREATER 0)
    message(FATAL_ERROR "pyco_script member check: ${count} member(s) of libpyco_script.a share a name with another (rename the source):${report}")
endif()
