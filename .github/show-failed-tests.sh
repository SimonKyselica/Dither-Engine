#!/usr/bin/env bash
# Shows why tests failed on the run's summary page. Without this you would have to
# sign in to GitHub and search the log.
# Usage: show-failed-tests.sh <build folder>
log="$1/Testing/Temporary/LastTest.log"
[ -f "$log" ] || exit 0

# GitHub cuts long messages, so there are two: a list of all failures, and the log
# from the first failure on. %0A is a new line inside a message.
show() {
    echo "::error title=$1::$(tr -d '\r' | head -c 3500 | sed 's/%/%25/g' | awk '{ printf "%s%%0A", $0 }')"
}
grep -E "ERROR: |test cases:|^Test (Passed|Failed)" "$log" | show "Failed tests"
grep -A 1000 -m 1 "^TEST CASE:" "$log" | show "Details"
