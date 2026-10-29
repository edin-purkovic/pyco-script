# The column check: run as
#   cmake -DROOT=<the source tree> -DFILES=<a file listing the files to check, each from ROOT, one a line>
#         -P pyco_script_column_check.cmake
# or, to check a tree as the build would, before anything copies it, without FILES: the list is then
# pyco_script_column_files.cmake's, the same definition the build's check reads.
#
# Every whole-line comment holds to 120 characters, its indentation counted: a `//` line of a C++ file, and a `#` line
# of a CMake file. Code and trailing comments are left alone, since .clang-format and the coding conventions give code
# no column limit and a trailing comment belongs to its code line. Characters are counted, not bytes, so a line with
# UTF-8 in it is measured as an editor shows it. Every line past the limit is named by its file and line, so a long
# comment breaks the build where it is written (plans/003 08-1b; docs/claude/verification.md).

if(NOT ROOT)
    message(FATAL_ERROR "pyco_script_column_check.cmake needs -DROOT=<the source tree>, and -DFILES=<the files to check> or none")
endif()

set(limit 120)
if(FILES)
    file(STRINGS "${FILES}" paths)
else()
    include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_column_files.cmake")
    pyco_script_column_files("${ROOT}" paths)
endif()
set(report "")
set(count 0)
foreach(path IN LISTS paths)
    if(path MATCHES "(^|/)CMakeLists\\.txt$" OR path MATCHES "\\.cmake$")
        set(mark "#")
    else()
        set(mark "//")
    endif()
    file(READ "${ROOT}/${path}" text)
    # One list element a line: the characters CMake's lists treat specially, swapped first for others of one byte, so
    # no line is split or joined and every length stays.
    string(REPLACE ";" "," text "${text}")
    string(REPLACE "[" "(" text "${text}")
    string(REPLACE "]" ")" text "${text}")
    string(REPLACE "\\" "/" text "${text}")
    string(REPLACE "\n" ";" lines "${text}")
    set(number 0)
    foreach(line IN LISTS lines)
        math(EXPR number "${number} + 1")
        string(LENGTH "${line}" bytes)
        if(bytes GREATER limit AND line MATCHES "^ *${mark}")
            # A UTF-8 character's bytes after its first are 0x80 to 0xBF: the characters are the bytes less those.
            string(HEX "${line}" hex)
            string(REGEX MATCHALL ".." pairs "${hex}")
            list(FILTER pairs INCLUDE REGEX "^[89ab]")
            list(LENGTH pairs following)
            math(EXPR characters "${bytes} - ${following}")
            if(characters GREATER limit)
                string(APPEND report "\n  ${path}:${number}: ${characters} characters")
                math(EXPR count "${count} + 1")
            endif()
        endif()
    endforeach()
endforeach()

if(count GREATER 0)
    message(FATAL_ERROR "pyco_script column check: ${count} comment line(s) past ${limit} characters:${report}")
endif()
