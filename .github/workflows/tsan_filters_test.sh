#!/bin/bash
# Checks that the GPU filters of tsan.yml are those of the ctest entries of Tests/CMakeLists.txt that
# tsan.yml repeats (no build, no network):
# - TSAN_GPU_SUITES: the filter of TestsOpenGLSoftware, then ":" and that of TestsOpenCLCPU;
# - TSAN_CUDA_SUITES: the filter of TestsCUDAFake on Linux (_natron_tests_cuda_fake_filter, before
#   the exclusions that it gets elsewhere).
# A pattern missing from one copy keeps its tests out of ThreadSanitizer's run of their own, where they
# run on the software renderers (in its main run they skip). Run it after changing either file:
# .github/workflows/tsan_filters_test.sh
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
cmake=$root/Tests/CMakeLists.txt
yml=$root/.github/workflows/tsan.yml
failed=0

# filter_of TEST: the --gtest_filter of add_test(NAME TEST COMMAND Tests ...), on that line or the next
filter_of() {
    grep -A1 "add_test(NAME $1 COMMAND Tests" "$cmake" | sed -n 's/.*"--gtest_filter=\([^"]*\)".*/\1/p' | head -n 1
}
# env_of NAME: the value of NAME in tsan.yml's env, on its line or, after ">-", on the next one
env_of() {
    awk -v name="$1" '
        $1 == name ":" { if ($2 == ">-") { getline; print $1 } else { print $2 }; exit }' "$yml"
}
same() {  # same NAME EXPECTED ACTUAL
    if [ -n "$2" ] && [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"
        echo "  Tests/CMakeLists.txt: ${2:-(not found)}"
        echo "  tsan.yml:             ${3:-(not found)}"
        failed=1
    fi
}

opengl=$(filter_of TestsOpenGLSoftware)
opencl=$(filter_of TestsOpenCLCPU)
cuda=$(sed -n 's/^ *set(_natron_tests_cuda_fake_filter "\([^"]*\)")$/\1/p' "$cmake")
same "TSAN_GPU_SUITES is TestsOpenGLSoftware's and TestsOpenCLCPU's filters" \
    "${opengl:+${opencl:+$opengl:$opencl}}" "$(env_of TSAN_GPU_SUITES)"
same "TSAN_CUDA_SUITES is TestsCUDAFake's filter" "$cuda" "$(env_of TSAN_CUDA_SUITES)"

exit "$failed"
