# A ctest entry (Tests/CMakeLists.txt: TestsUninitializedUpscale, TestsLargeProjectIsolation, TestsOcioPluginRecord)
# that runs the Tests binary (TESTS) with the gtest filter FILTER, REPEAT times in one process (--gtest_repeat), and
# shows as skipped when the test SKIPPED, one of FILTER, is skipped, but only if the run passed: it prints
# NATRON_CTEST_SKIPPED, which the entry's SKIP_REGULAR_EXPRESSION matches, only then. A SKIP_REGULAR_EXPRESSION that
# matches the output of Tests itself takes precedence over the exit status, so a failure of another test of the run,
# or a crash after the skipped test (at exit), was reported as a skip.
foreach(v TESTS FILTER REPEAT SKIPPED)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "TestsSkippedOnlyIfPassed.cmake: ${v} is not set")
    endif()
endforeach()
# TIMEOUT: in seconds, less than the entry's, so that Tests doesn't outlive this script
if(NOT DEFINED TIMEOUT)
    set(TIMEOUT 570)
endif()

execute_process(COMMAND "${TESTS}" "--gtest_filter=${FILTER}" "--gtest_repeat=${REPEAT}"
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ECHO_OUTPUT_VARIABLE TIMEOUT ${TIMEOUT})
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Tests --gtest_filter=${FILTER} failed (${rc})")
endif()
string(FIND "${out}" "[  SKIPPED ] ${SKIPPED}" skipped)
if(NOT skipped EQUAL -1)
    message("NATRON_CTEST_SKIPPED: ${SKIPPED} was skipped, the other tests passed")
endif()
