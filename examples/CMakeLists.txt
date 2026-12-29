# examples/: programs that embed Pyco Script, written to be read (plans/007-boundary 07-3). Each is built as a host
# builds its own, over pyco-script/pyco_script.h and the library alone, and its ctest entry holds what it prints to the
# expected.txt beside it, byte for byte, on every preset.

foreach(name wanderers)
    set(target pyco-script-example-${name})
    add_executable(${target} ${name}/${name}.cpp)
    target_link_libraries(${target} PRIVATE pyco_script)
    pyco_script_configure_host(${target})
    add_test(NAME ${target}
        COMMAND "${CMAKE_COMMAND}"
            "-DPROGRAM=$<TARGET_FILE:${target}>"
            "-DARGUMENTS=${CMAKE_CURRENT_SOURCE_DIR}/${name}"
            "-DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/${name}/expected.txt"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")
endforeach()
