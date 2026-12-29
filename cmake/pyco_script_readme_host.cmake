# Cuts the README's C++ program out of it, or its C one, for tests/CMakeLists.txt to build as a host builds its own
# (plans/007-boundary 07-2, 08):
#
#   cmake -DREADME=<README.md> -DHOST=<the .cpp or .c to write> -DPRINTS=<the .txt to write> [-DKIND=c]
#         -P pyco_script_readme_host.cmake
#
# HOST gets the ```cpp block's lines, or the ```c block's, under a #line, so an error of the compiler's names the
# README's own line; PRINTS gets the ```text block that follows the C++ one, what both programs print. It fails when the
# README holds another number of either than one, or no such block after the first.

if(NOT README OR NOT HOST OR NOT PRINTS)
    message(FATAL_ERROR "pyco_script_readme_host.cmake needs -DREADME, -DHOST and -DPRINTS")
endif()
file(READ "${README}" text)

# The first block of `kind` in `from`: its lines in <out>, and what follows it in <out>_REST; <out>_BEFORE what comes
# before it.
function(cut_block from kind out)
    string(FIND "${from}" "\n```${kind}\n" begin)
    if(begin EQUAL -1)
        message(FATAL_ERROR "${README} holds no ```${kind} block where one is read")
    endif()
    string(SUBSTRING "${from}" 0 ${begin} before)
    string(LENGTH "\n```${kind}\n" fence)
    math(EXPR begin "${begin} + ${fence}")
    string(SUBSTRING "${from}" ${begin} -1 rest)
    string(FIND "${rest}" "\n```\n" end)
    string(SUBSTRING "${rest}" 0 ${end} block)
    math(EXPR end "${end} + 4")
    string(SUBSTRING "${rest}" ${end} -1 rest)
    set(${out} "${block}" PARENT_SCOPE)
    set(${out}_REST "${rest}" PARENT_SCOPE)
    set(${out}_BEFORE "${before}" PARENT_SCOPE)
endfunction()

if(KIND STREQUAL "c")
    cut_block("${text}" c c_program)
    string(FIND "${c_program_REST}" "\n```c\n" another)
    if(NOT another EQUAL -1)
        message(FATAL_ERROR "${README} holds more than one C program, and this check builds one")
    endif()
endif()
cut_block("${text}" cpp program)
string(FIND "${program_REST}" "\n```cpp\n" another)
if(NOT another EQUAL -1)
    message(FATAL_ERROR "${README} holds more than one C++ program, and this check builds one")
endif()
cut_block("${program_REST}" text prints)
string(FIND "${prints_BEFORE}" "\n```" between)
if(NOT between EQUAL -1)
    message(FATAL_ERROR "${README}: another block stands between the C++ program and what it prints")
endif()

if(KIND STREQUAL "c")
    set(program "${c_program}")
    set(program_BEFORE "${c_program_BEFORE}")
endif()
# The program's first line in the README: the lines before the block's fence, the fence's own, and one.
string(REGEX MATCHALL "\n" lines "${program_BEFORE}")
list(LENGTH lines line)
math(EXPR line "${line} + 3")
file(WRITE "${HOST}" "#line ${line} \"${README}\"\n${program}\n")
file(WRITE "${PRINTS}" "${prints}\n")
