#!/bin/sh
# Keep failed test names in GitHub's job annotations when the logs are unavailable.
set -eu
build=$1
shift

status=0
ctest --test-dir "$build" "$@" || status=$?
if [ "$status" -ne 0 ] && [ -r "$build/Testing/Temporary/LastTestsFailed.log" ]; then
    while IFS=: read -r number name; do
        case "$number:$name" in
            *[!a-zA-Z0-9_.:-]* | :* | *:) continue ;;
        esac
        printf '::error title=CTest::%s failed\n' "$name"
    done < "$build/Testing/Temporary/LastTestsFailed.log"
fi
exit "$status"
