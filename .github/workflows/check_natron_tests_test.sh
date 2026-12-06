#!/bin/bash
# Unit test of check_natron_tests.sh on made-up Natron-Tests results (no Natron, no GitHub): a run
# where every test passed or is a known failure passes; a failure that isn't a known failure, an
# unexpected pass, a missing summary or result lines that end in CR fail. Run it after changing
# check_natron_tests.sh: .github/workflows/check_natron_tests_test.sh (the script runs with the
# bash that runs this test: /bin/bash check_natron_tests_test.sh tests it with macOS' bash 3.2).
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/check_natron_tests.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

# check NAME EXPECTED_STATUS EXPECTED_OUTPUT_REGEX: runs the script on $tmp/result.txt and
# $tmp/summary.txt
check() {
    local status=0 out
    out=$("$BASH" "$script" "$tmp/result.txt" "$tmp/summary.txt" 2>&1) || status=$?
    if [ "$status" = "$2" ] && { [ -z "$3" ] || echo "$out" | grep -Eq "$3"; }; then
        echo "PASS $1"
    else
        echo "FAIL $1 (status $status, expected $2; expected output matching: $3)"; echo "$out" | sed 's/^/  /'
        failed=1
    fi
}

# summary PASS FAIL KNOWN UNEXPECTED RESULT [FAILED_TESTS]
summary() {
    {
        echo "PASS: $1"
        echo "FAIL: $2${6:+ ( $6 )}"
        echo "KNOWN FAIL: $3"
        echo "UNEXPECTED PASS: $4"
        echo "RESULT: $5"
    } > "$tmp/summary.txt"
}

# 1. every test passed or is a known failure (TestTile, a known failure on Linux only, passes)
printf '%s\n' 'TestBlur : PASS' 'TestTile : PASS' 'TestTexture : KNOWN FAIL' 'TestRotoParity/roto_inverted : KNOWN FAIL' > "$tmp/result.txt"
summary 2 0 2 0 PASS
check "known failures only" 0 ''

# 2. a failure that isn't a known failure fails the job (it was only a warning on Windows)
printf '%s\n' 'TestBlur : PASS' 'TestBilateral : FAIL' 'TestTexture : KNOWN FAIL' > "$tmp/result.txt"
summary 1 1 1 0 FAIL TestBilateral
check "a failure that isn't a known failure" 1 '::error::Natron-Tests: TestBilateral failed'

# 3. an unexpected pass fails the job
printf '%s\n' 'TestBlur : PASS' 'TestTexture : UNEXPECTED PASS' > "$tmp/result.txt"
summary 1 0 0 1 'FAIL'
check "an unexpected pass" 1 'TestTexture is a known failure that passed'

# 4. the counts fail the job even with RESULT: PASS (a Natron-Tests whose runTests.sh doesn't fail
# on unexpected passes or failures)
printf '%s\n' 'TestBlur : PASS' 'TestTexture : UNEXPECTED PASS' > "$tmp/result.txt"
summary 1 0 0 1 PASS
check "UNEXPECTED PASS: 1 with RESULT: PASS" 1 '::error::Natron-Tests failed'
printf '%s\n' 'TestBlur : PASS' 'TestBilateral : FAIL' > "$tmp/result.txt"
summary 1 1 0 0 PASS TestBilateral
check "FAIL: 1 with RESULT: PASS" 1 '::error::Natron-Tests failed'

# 5. RESULT: FAIL with counts of zero (the counts are not all there is)
printf '%s\n' 'TestBlur : PASS' > "$tmp/result.txt"
summary 1 0 0 0 FAIL
check "RESULT: FAIL" 1 '::error::Natron-Tests failed'

# 6. result lines that end in CR (a Natron-Tests that doesn't count them): they would be left out
# of the counts, so the summary can't be trusted
printf '%s\n' 'TestBlur : PASS' > "$tmp/result.txt"
printf '%s\r\n' 'TestRotoParity/roto_inverted : FAIL' >> "$tmp/result.txt"
summary 1 0 0 0 PASS
check "result lines that end in CR" 1 'end in CR'
# and the failures that were counted are still listed one by one
printf '%s\n' 'TestBilateral : FAIL' >> "$tmp/result.txt"
check "CR lines and a failure" 1 'TestBilateral failed'

# 7. no summary: runTests.sh did not finish
rm "$tmp/summary.txt"
check "no summary" 1 'Natron-Tests did not finish'

# 8. no argument: usage
status=0; "$BASH" "$script" > /dev/null 2>&1 || status=$?
if [ "$status" = 2 ]; then echo "PASS usage"; else echo "FAIL usage (status $status)"; failed=1; fi

if [ "$failed" != 0 ]; then echo "check_natron_tests_test.sh: FAILED"; exit 1; fi
echo "check_natron_tests_test.sh: all passed"
