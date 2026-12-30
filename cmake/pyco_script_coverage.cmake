# The coverage run (plans/003 10 R5, Q5), the `pyco-script-coverage` ctest entry of the coverage preset:
#
#   cmake -DBIN=<the suites' directory> -DWORK=<a scratch directory> -DROOT=<the repository> -DSEED=<standing seed>
#         -DPROFDATA=<llvm-profdata> -DCOV=<llvm-cov> -DCODES=<pyco-script-coverage-codes> -DPYTHON=<python3>
#         [-DDEBUGGER=<lldb>] -P pyco_script_coverage.cmake
#
# Every fuzz on its standing seed, as ctest's standing-seed entries run them, each process with a profile and a count
# file of its own, the generator's and the bytecode fuzz's at 10 times their default inputs: at their defaults, 500
# programs and 2000 mutants, rows such as a float64 `<=` fused into a branch or a checked float64-to-uint32 conversion
# are drawn in few programs or none, and two of the verifier's rules are broken by no mutant, while 5000 and 20000
# reached every row and every rule at 003-10-2. At 003-10-3-3 they reach every rule and 330 rows of 331: a guarded
# float32-to-int8 conversion is written in about 5 programs in 5000 and runs in fewer, so its row,
# convert_checked_float32_to_int8, was dispatched by 4 of the standing seed's programs at 10-2 and by none once AQ52's
# take-back shifted the draws. At 005/01-3b, 01-3's struct draws shifted them again:
# convert_checked_float64_to_uint8 was dispatched by none, and the bytecode fuzz's 20000 mutants broke every rule but
# record_depth, which a run of 100,000 on debug breaks. At 005/02-1b, methods' draws shifted them once more:
# saturating_float32_to_int8 was dispatched by none, and result_unwritten broken by no mutant. The VM suite's
# every_row_runs_as_the_evaluator_runs_it holds every value row, and the bytecode suite's verifier cases each rule at
# its edge (record_depth at 64 and 65 deep, result_unwritten by "a result never written"), whatever the fuzz draws. Then
# the profiles merged and the library's coverage printed, a line per module of pyco-script/src, lines and branches, with
# the bytecode fuzz's rejections by rule (AQ71), the verifier's rules no mutant broke and the VM's rows no run
# dispatched, named, and the run's time. The library alone is instrumented, so the figures are its.
# They are printed, never asserted (R5), but for the rows: a fuzz that fails fails the run, and so does a row of the
# table, a `string_call` built-in or a parser's type no process dispatched (AQ330, 005-10-2), since the runs below
# include the cases that name each row the fuzzes' draws may miss. DEBUGGER runs each
# process under lldb, the codes tool's too, as every run of a program of ours is (AQ118, pyco_script_lldb.cmake), so a
# crash stops in the debugger and writes no crash report. Every
# program of the preset is linked with the profile runtime, the codes tool too, so each is given its profile's path: one
# left without writes `default.profraw` where it runs.

include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")
foreach(name IN ITEMS BIN WORK ROOT SEED PROFDATA COV CODES PYTHON)
    if(NOT DEFINED ${name} OR "${${name}}" STREQUAL "")
        message(FATAL_ERROR "pyco_script_coverage.cmake needs -D${name}=...")
    endif()
endforeach()

string(TIMESTAMP started "%s" UTC)
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

# The fuzzes ctest runs on their standing seed (tests/CMakeLists.txt), each `<suite>|<cases>|<more arguments>`.
set(runs
    "pyco-script-syntax-tests|lexer_survives_random_input parser_survives_random_expressions|"
    "pyco-script-spec-tests|parser_survives_mutated_examples checker_survives_mutated_examples ir_survives_mutated_programs|"
    "pyco-script-spec-tests|bytecode_survives_mutated_programs|--iterations=20000"
    # The coverage-guided fuzzer's targets (plans/003 10 R20), plain mutators here, which has no coverage hooks.
    "pyco-script-spec-tests|sources_fuzzed_by_coverage blocks_fuzzed_by_coverage|"
    "pyco-script-generator-tests|generated_programs_run_alike|--iterations=5000"
    # AQ798: generated programs called by a host, one by one and by batches, their work counted and their values kept,
    # whose charge sites no constant runs.
    "pyco-script-generator-tests|a_host_calls_every_program_alike|"
    "pyco-script-api-tests|api_operations_fuzzed|"
    # AQ330 (005-10-2): the cases that name the rows no fuzz is sure to draw, each dispatched on the VM, and every
    # parser by each type of its kind (R10), so a row undispatched fails the run instead of moving with the draws.
    "pyco-script-vm-tests|every_row_runs_as_the_evaluator_runs_it|"
    "pyco-script-codegen-tests|the_rows_the_fuzzes_miss_are_dispatched parsed_numbers_round_trip_on_every_engine|"
    # The same for the charging VM (plans/006-abstraction 04 R25): the constants of every kind of work the measure
    # has, which name the rows no drawn constant is sure to run, a constant that traps by its message, and the constants
    # read back by each type.
    "pyco-script-semantic-tests|each_kind_of_work_reaches_the_step_limit module_constants_run_their_calls a_trap_labels_its_stack|")

set(index 0)
set(binaries "")
set(code_files "")
set(unbroken "")
set(rejections "")
set(generator_profiles "")
foreach(run IN LISTS runs)
    string(REPLACE "|" ";" parts "${run}")
    list(GET parts 0 suite)
    list(GET parts 1 cases)
    list(LENGTH parts length)
    set(more "")
    if(length GREATER 2)
        list(GET parts 2 more)
    endif()
    separate_arguments(cases UNIX_COMMAND "${cases}")
    separate_arguments(more UNIX_COMMAND "${more}")
    set(program "${BIN}/${suite}")
    # No case's time limit: the instrumented build at these counts runs past the runner's 60 s, and ctest's timeout
    # bounds the whole run.
    pyco_script_lldb_run(run TIMEOUT 3600 ENVIRONMENT "LLVM_PROFILE_FILE=${WORK}/run${index}.profraw" "PYCO_SCRIPT_CODE_COUNTS=${WORK}/codes${index}.txt"
                         COMMAND "${program}" ${cases} ${more} "--seed=${SEED}" --case-seconds=0)
    set(output "${run_OUTPUT}")
    set(result "${run_RESULT}")
    # Its summary line, `<suite>: N cases, M checks, 0 failed`, whatever the debugger adds around it.
    if(NOT output MATCHES "${suite}: [0-9]+ cases, [0-9]+ checks, 0 failed" OR output MATCHES "stop reason")
        message(FATAL_ERROR "pyco_script coverage: ${suite} ${cases} --seed=${SEED} failed (${result})\n--- output ---\n${output}")
    endif()
    if(output MATCHES "the bytecode fuzz's rules no mutant broke:([^\n]*)")
        string(STRIP "${CMAKE_MATCH_1}" unbroken)
    endif()
    if(output MATCHES "the bytecode fuzz's rejections by rule:([^\n]*)")
        string(STRIP "${CMAKE_MATCH_1}" rejections)
    endif()
    if(NOT program IN_LIST binaries)
        list(APPEND binaries "${program}")
    endif()
    list(APPEND code_files "${WORK}/codes${index}.txt")
    # 005/11 R4: the process whose programs meet each other's engines writes each name's count of the programs that
    # dispatched it beside its counts, over which the floors are held.
    if(cases STREQUAL "generated_programs_run_alike")
        set(generator_programs "${WORK}/codes${index}.txt.programs")
    endif()
    # 006/05 R2: the generator's own profiles and program, which the charge sites' coverage reads alone.
    if(suite STREQUAL "pyco-script-generator-tests")
        list(APPEND generator_profiles "${WORK}/run${index}.profraw")
        set(generator_program "${program}")
    endif()
    math(EXPR index "${index} + 1")
endforeach()

file(GLOB profiles "${WORK}/*.profraw")
execute_process(
    COMMAND "${PROFDATA}" merge -sparse ${profiles} -o "${WORK}/merged.profdata"
    RESULT_VARIABLE result
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script coverage: llvm-profdata merge failed: ${errors}")
endif()

# The library's files' summaries, from every program that ran: each holds the library's coverage mapping.
list(GET binaries 0 first)
set(objects "")
foreach(binary IN LISTS binaries)
    if(NOT binary STREQUAL first)
        list(APPEND objects -object "${binary}")
    endif()
endforeach()
execute_process(
    COMMAND "${COV}" export -summary-only "-instr-profile=${WORK}/merged.profdata" "${first}" ${objects}
    OUTPUT_VARIABLE exported
    RESULT_VARIABLE result
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script coverage: llvm-cov export failed: ${errors}")
endif()

# Sums by module of pyco-script/src, in the library's order (CMakeLists.txt's PYCO_SCRIPT_MODULES).
set(modules core source diagnostics bytecode host vm syntax semantic ir codegen compile_time api)
foreach(module IN LISTS modules)
    foreach(what IN ITEMS lines_count lines_covered branches_count branches_covered)
        set(${module}_${what} 0)
    endforeach()
endforeach()
string(JSON files GET "${exported}" data 0 files)
string(JSON file_count LENGTH "${files}")
math(EXPR last "${file_count} - 1")
foreach(at RANGE ${last})
    string(JSON path GET "${files}" ${at} filename)
    if(NOT path MATCHES "/pyco-script/src/([a-z_]+)/")
        continue()
    endif()
    set(module "${CMAKE_MATCH_1}")
    if(NOT module IN_LIST modules)
        continue()
    endif()
    foreach(kind IN ITEMS lines branches)
        string(JSON count GET "${files}" ${at} summary ${kind} count)
        string(JSON covered GET "${files}" ${at} summary ${kind} covered)
        math(EXPR ${module}_${kind}_count "${${module}_${kind}_count} + ${count}")
        math(EXPR ${module}_${kind}_covered "${${module}_${kind}_covered} + ${covered}")
    endforeach()
endforeach()

# `covered` of `count` as a percentage to one decimal.
function(_pyco_script_percent covered count out)
    if(count EQUAL 0)
        set(${out} "-" PARENT_SCOPE)
        return()
    endif()
    math(EXPR tenths "(${covered} * 1000 + ${count} / 2) / ${count}")
    math(EXPR whole "${tenths} / 10")
    math(EXPR fraction "${tenths} % 10")
    set(${out} "${whole}.${fraction}%" PARENT_SCOPE)
endfunction()

set(report "")
foreach(kind IN ITEMS lines branches)
    set(total_${kind}_count 0)
    set(total_${kind}_covered 0)
endforeach()
foreach(module IN LISTS modules)
    _pyco_script_percent(${${module}_lines_covered} ${${module}_lines_count} lines)
    _pyco_script_percent(${${module}_branches_covered} ${${module}_branches_count} branches)
    string(APPEND report "pyco_script coverage: ${module}: lines ${${module}_lines_covered} of ${${module}_lines_count} (${lines}), "
                         "branches ${${module}_branches_covered} of ${${module}_branches_count} (${branches})\n")
    foreach(kind IN ITEMS lines branches)
        math(EXPR total_${kind}_count "${total_${kind}_count} + ${${module}_${kind}_count}")
        math(EXPR total_${kind}_covered "${total_${kind}_covered} + ${${module}_${kind}_covered}")
    endforeach()
endforeach()
_pyco_script_percent(${total_lines_covered} ${total_lines_count} lines)
_pyco_script_percent(${total_branches_covered} ${total_branches_count} branches)
string(APPEND report "pyco_script coverage: the library: lines ${total_lines_covered} of ${total_lines_count} (${lines}), "
                     "branches ${total_branches_covered} of ${total_branches_count} (${branches})\n")
string(APPEND report "pyco_script coverage: the verifier's rejections by rule: ${rejections}\n")
string(APPEND report "pyco_script coverage: the verifier's rules no mutant broke: ${unbroken}\n")

# R4 (005/11): the generator's own reach, each name it dispatched in fewer than 5 of its programs listed with its
# reason in tests/coverage/generator_unreached.txt, or the tool fails. R1 (006/05): the charging VM's over the same
# programs, by the same floor, its list tests/coverage/compile_time_unreached.txt.
pyco_script_lldb_run(run TIMEOUT 600 STDOUT "${WORK}/codes-report.txt" ENVIRONMENT "LLVM_PROFILE_FILE=${WORK}/codes.profraw"
                     COMMAND "${CODES}" "--programs=${generator_programs}" "--unreached=${ROOT}/tests/coverage/generator_unreached.txt"
                             "--compile-time-unreached=${ROOT}/tests/coverage/compile_time_unreached.txt" ${code_files})
set(codes "")
if(EXISTS "${WORK}/codes-report.txt")
    file(READ "${WORK}/codes-report.txt" codes)
endif()
# AQ330: the tool fails on a row, a built-in or a parser's type no process dispatched, its names in its report; and R4
# and R1, on a name the generator's programs reached in fewer than 5 on either VM and its list does not hold.
if(NOT run_RESULT STREQUAL "0")
    message(FATAL_ERROR "pyco_script coverage: pyco-script-coverage-codes failed (${run_RESULT}):\n${codes}${run_OUTPUT}")
endif()
string(APPEND report "${codes}")

# R2 (006/05): the charging VM's charge sites over the generator's programs, as constants and as a host calls them
# (AQ798), each run by none named with its reason in tests/coverage/charge_sites_unreached.txt, or the tool fails. The
# other suites' cases reach more, so their profiles are never merged in. The export goes to a file: its records hold
# every region of every function.
execute_process(
    COMMAND "${PROFDATA}" merge -sparse ${generator_profiles} -o "${WORK}/generator.profdata"
    RESULT_VARIABLE result
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script coverage: llvm-profdata merge of the generator's profiles failed: ${errors}")
endif()
execute_process(
    COMMAND "${COV}" export "-instr-profile=${WORK}/generator.profdata" "${generator_program}"
    OUTPUT_FILE "${WORK}/generator-export.json"
    RESULT_VARIABLE result
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script coverage: llvm-cov export of the generator's profile failed: ${errors}")
endif()
execute_process(
    COMMAND "${PYTHON}" -I "${ROOT}/tools/verification/charging_lines.py" --coverage "${WORK}/generator-export.json"
            --reasons "${ROOT}/tests/coverage/charge_sites_unreached.txt" "${ROOT}/pyco-script/src/vm/vm.cpp"
    OUTPUT_VARIABLE sites
    RESULT_VARIABLE result
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script coverage: charging_lines.py --coverage failed (${result}):\n${sites}${errors}")
endif()
string(APPEND report "${sites}")

string(TIMESTAMP ended "%s" UTC)
math(EXPR seconds "${ended} - ${started}")
string(APPEND report "pyco_script coverage: ${index} processes on the standing seed ${SEED}, in ${seconds} s")
message(STATUS "${report}")
