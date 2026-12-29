# The files the column check reads, defined once: the build's check (CMakeLists.txt) and the check run by itself on a
# tree (cmake/pyco_script_column_check.cmake without FILES) both take their list from here, so a run that checks a tree
# before copying it checks what the build will.
#
#   pyco_script_column_files(<the source tree> <the variable to set>)
#
# sets the variable to the sorted list of the sources, headers, CMake files and tools, each from the tree. In a
# configure the glob is CONFIGURE_DEPENDS, so a file added later reconfigures the build; a script (-P) has no build to
# rerun, and CMake allows the flag only in a project.
function(pyco_script_column_files root out)
    if(CMAKE_SCRIPT_MODE_FILE)
        set(depends)
    else()
        set(depends CONFIGURE_DEPENDS)
    endif()
    file(GLOB_RECURSE files ${depends} LIST_DIRECTORIES false RELATIVE "${root}"
        "${root}/pyco-script/*.h" "${root}/pyco-script/*.cpp" "${root}/pyco-script/*.inc"
        "${root}/tests/*.h" "${root}/tests/*.cpp" "${root}/tests/*.inc" "${root}/tests/*.c"
        "${root}/cmake/*.h" "${root}/cmake/*.cpp" "${root}/cmake/*.cmake"
        "${root}/tools/*.h" "${root}/tools/*.cpp"
        "${root}/benchmarks/*.h" "${root}/benchmarks/*.cpp"
        "${root}/pyco-script/*CMakeLists.txt" "${root}/tests/*CMakeLists.txt" "${root}/cmake/*CMakeLists.txt"
        "${root}/benchmarks/*CMakeLists.txt"
        "${root}/examples/*.h" "${root}/examples/*.cpp" "${root}/examples/*CMakeLists.txt")
    list(APPEND files CMakeLists.txt)
    list(SORT files)
    set(${out} "${files}" PARENT_SCOPE)
endfunction()
