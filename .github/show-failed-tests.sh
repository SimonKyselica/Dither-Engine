#!/usr/bin/env bash
# Shows why tests failed on the run's summary page. Without this you would have to
# sign in to GitHub and search the log.
# Usage: show-failed-tests.sh <build folder>
log="$1/Testing/Temporary/LastTest.log"
[ -f "$log" ] || exit 0
# %0A is a new line inside one of GitHub's messages.
text=$(tr -d '\r' < "$log" | tail -c 12000 | sed 's/%/%25/g' | awk '{ printf "%s%%0A", $0 }')
echo "::error title=Failed tests::$text"
