#!/bin/bash
# Judge the Natron-Tests results of a package job, as tools/docker/natron-test.sh does for Linux:
# exit status 0 only if every test passed or is a known failure. Used by build_installer.yml
# ("Check the Natron-Tests results"), which publishes the Windows packages only if it passes.
#
#   check_natron_tests.sh RESULTS SUMMARY
#
# RESULTS is runTests.sh's result.txt ("<test> : PASS|FAIL|KNOWN FAIL|UNEXPECTED PASS|SKIP" lines;
# SKIP: every conf of the test needs a later Natron, neither a pass nor a failure) and SUMMARY its
# summary.txt (the counts, then "RESULT: PASS|FAIL"; a CONF ERRORS line, a conf that runTests.sh
# can't use, makes it FAIL), written last. Prints a GitHub
# Actions error for each test that failed and isn't a known failure, and for each known failure
# that passed (UNEXPECTED PASS). Exit status 1 if SUMMARY is missing (runTests.sh did not finish)
# or RESULTS is missing, if a result line ends in CR (runTests.sh could not count it: a
# Natron-Tests older than the CRLF fix), or if SUMMARY counts a failure or an unexpected pass, or
# doesn't say "RESULT: PASS".
set -euo pipefail

[ $# = 2 ] || { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
results=$1
summary=$2

if [ ! -f "$summary" ]; then
    echo "::error::no Natron-Tests summary ($summary): Natron-Tests did not finish"
    exit 1
fi
status=0
if [ ! -f "$results" ]; then
    echo "::error::no Natron-Tests results ($results)"
    status=1
else
    if grep -q $'\r' "$results"; then
        echo "::error::Natron-Tests result lines end in CR, which runTests.sh doesn't count: use a Natron-Tests with the CRLF fix"
        status=1
    fi
    sed -n -e 's/ : FAIL$//p' "$results" | while IFS= read -r t; do
        echo "::error::Natron-Tests: $t failed and isn't a known failure"
    done
    sed -n -e 's/ : UNEXPECTED PASS$//p' "$results" | while IFS= read -r t; do
        echo "::error::Natron-Tests: $t is a known failure that passed (UNEXPECTED PASS): remove it from Natron-Tests' integration/known_failures/"
    done
fi
# the counts, also with a Natron-Tests whose runTests.sh doesn't fail on unexpected passes yet
if grep -q '^FAIL: [1-9]' "$summary" || grep -q '^UNEXPECTED PASS: [1-9]' "$summary" || ! grep -qx 'RESULT: PASS' "$summary"; then
    echo "::error::Natron-Tests failed: $(tr '\n' ';' < "$summary")"
    status=1
fi
exit "$status"
