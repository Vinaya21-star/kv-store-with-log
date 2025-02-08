#!/bin/sh
# Usage: cli_test.sh <path to kv>
kv=$1
folder=$(mktemp -d) || exit 1
trap 'rm -rf "$folder"' EXIT
db=$folder/db
failures=0

# expect <exit status> <output> <kv arguments...>
expect() {
  expected_status=$1
  expected_output=$2
  shift 2
  output=$("$kv" "$@" 2>"$folder/errors")
  status=$?
  if [ "$status" -ne "$expected_status" ] || [ "$output" != "$expected_output" ]; then
    echo "FAILED: kv $*"
    echo "  expected status $expected_status, output '$expected_output'"
    echo "  got status $status, output '$output', errors: $(cat "$folder/errors")"
    failures=$((failures + 1))
  fi
}

# Every line is a new process, so each result comes from the log.
expect 1 ""            "$db" get name
expect 0 ""            "$db" put name "Ada Lovelace"
expect 0 "Ada Lovelace" "$db" get name
expect 0 ""            "$db" put name Grace
expect 0 ""            "$db" put empty ""
expect 0 ""            "$db" get empty
expect 0 ""            "$db" compact
expect 0 "Grace"       "$db" get name
expect 0 ""            "$db" del name
expect 1 ""            "$db" del name
expect 1 ""            "$db" get name

# Wrong use must not create a database.
expect 2 ""
expect 2 "" "$folder/unused"
expect 2 "" "$folder/unused" put key
expect 2 "" "$folder/unused" get key extra
expect 2 "" "$folder/unused" unknown
[ ! -e "$folder/unused" ] || { echo "FAILED: a database was created"; failures=1; }
expect 2 "" "$db" put "" value

# A cut-off write is removed with a warning.
printf half >>"$db/log"
expect 0 "" "$db" get empty
grep -q "removed a half-finished write of 4 bytes" "$folder/errors" ||
  { echo "FAILED: no warning about the cut-off write"; failures=1; }

[ "$failures" -eq 0 ]
