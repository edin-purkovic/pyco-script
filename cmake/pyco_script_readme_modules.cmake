# The README's list of the library's modules held to the library's own: run as
#   cmake -DREADME=<README.md> -DMODULES=<the library's modules, ;-separated> -P pyco_script_readme_modules.cmake
#
# The row of `pyco-script/src/` in the README's layout names each module in backticks, all of them and no other
# (plans/007-boundary 07-4, AQ767: `host` was missing from it for five stages).

if(NOT README OR NOT MODULES)
    message(FATAL_ERROR "pyco_script_readme_modules.cmake needs -DREADME=<README.md> and -DMODULES=<modules>")
endif()
file(STRINGS "${README}" rows REGEX "^\\| `pyco-script/src/` \\| ")
list(LENGTH rows count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "pyco_script readme check: README.md has ${count} rows for `pyco-script/src/`, where its layout has one")
endif()
string(REGEX REPLACE "^\\| `pyco-script/src/` \\| " "" row "${rows}")
string(REGEX MATCHALL "`[a-z_]+`" named "${row}")
list(TRANSFORM named REPLACE "`" "")
set(missing "${MODULES}")
list(REMOVE_ITEM missing ${named})
set(unknown "${named}")
list(REMOVE_ITEM unknown ${MODULES})
list(REMOVE_DUPLICATES named)
if(missing OR unknown)
    message(FATAL_ERROR "pyco_script readme check: the README's list of modules lacks `${missing}` and has `${unknown}`, which the library has not")
endif()
list(LENGTH named count)
message(STATUS "pyco_script readme check: ${count} modules, each named")
