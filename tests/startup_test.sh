#!/bin/sh
# Start-up and shutdown behaviour of the real server. Run from the project root:  make startup-test
SERVER=${SERVER:-./build/server}
ROOT=$(pwd)
pass=0; fail=0
t() { if [ "$2" = "yes" ]; then pass=$((pass + 1)); echo "  [PASS] $1"; else fail=$((fail + 1)); echo "  [FAIL] $1"; fi; }
has() { grep -q -- "$2" "$1" && echo yes || echo no; }
TMP=$(mktemp -d); trap 'kill $P1 $P2 2>/dev/null; rm -rf "$TMP"' EXIT
wait_up() { i=0; until curl -s "http://127.0.0.1:$1/api/health" >/dev/null 2>&1; do i=$((i + 1)); [ "$i" -gt 50 ] && return 1; sleep 0.1; done; }

echo "Port handling"
"$SERVER" --port 18501 >"$TMP/a.log" 2>&1 & P1=$!; wait_up 18501
t "first server starts" "$(curl -s http://127.0.0.1:18501/api/health | grep -q ok && echo yes || echo no)"
"$SERVER" --port 18501 >"$TMP/b.log" 2>&1; rc=$?
t "second server on the same port exits with an error" "$([ "$rc" -ne 0 ] && echo yes || echo no)"
t "message names the port" "$(has "$TMP/b.log" 'Port 18501')"
t "message suggests another port and says nothing was stopped" "$( [ "$(has "$TMP/b.log" '\-\-port 18502')" = yes ] && [ "$(has "$TMP/b.log" 'nothing was stopped')" = yes ] && echo yes || echo no)"
t "the first server is still running and untouched" "$(curl -s http://127.0.0.1:18501/api/health | grep -q ok && echo yes || echo no)"
kill -INT $P1; wait $P1; t "Ctrl+C (SIGINT) shuts down cleanly with exit status 0" "$([ $? -eq 0 ] && echo yes || echo no)"
"$SERVER" --port 18501 >"$TMP/c.log" 2>&1 & P2=$!
t "immediate restart on the same port works" "$(wait_up 18501 && echo yes || echo no)"
kill -TERM $P2; wait $P2; t "SIGTERM shuts down cleanly with exit status 0" "$([ $? -eq 0 ] && echo yes || echo no)"

echo "Bad arguments"
"$SERVER" --port abc >"$TMP/d.log" 2>&1; t "non-numeric port rejected with a message" "$([ $? -ne 0 ] && [ "$(has "$TMP/d.log" 'Invalid port')" = yes ] && echo yes || echo no)"
"$SERVER" --port 70000 >"$TMP/d.log" 2>&1; t "port above 65535 rejected" "$([ $? -ne 0 ] && echo yes || echo no)"
"$SERVER" --bogus >"$TMP/d.log" 2>&1; t "unknown option prints usage and fails" "$([ $? -ne 0 ] && [ "$(has "$TMP/d.log" usage)" = yes ] && echo yes || echo no)"

echo "Data and web files"
"$SERVER" --data /nonexistent --port 18502 >"$TMP/e.log" 2>&1; t "missing data folder: exit 1 with a clear message and hint" "$([ $? -ne 0 ] && [ "$(has "$TMP/e.log" 'Cannot start: cannot open file')" = yes ] && [ "$(has "$TMP/e.log" 'Hint')" = yes ] && echo yes || echo no)"
mkdir "$TMP/bad"; cp data/goals.json "$TMP/bad/"; echo '{"topics":[' > "$TMP/bad/topics.json"
"$SERVER" --data "$TMP/bad" --port 18502 >"$TMP/e.log" 2>&1; t "corrupt topics.json is refused (exit 1, JSON error reported)" "$([ $? -ne 0 ] && [ "$(has "$TMP/e.log" 'invalid JSON')" = yes ] && echo yes || echo no)"
echo '{"topics":[{"id":"a","name":"A","category":"X","hours":1,"value":5,"difficulty":1,"prereqs":["b"]},{"id":"b","name":"B","category":"X","hours":1,"value":5,"difficulty":1,"prereqs":["a"]}]}' > "$TMP/bad/topics.json"
echo '{"goals":[{"id":"g","name":"G","description":"","target_topic":"a","optional_topics":[]}]}' > "$TMP/bad/goals.json"
"$SERVER" --data "$TMP/bad" --port 18502 >"$TMP/e.log" 2>&1; t "circular dependency in the data is rejected before the server starts" "$([ $? -ne 0 ] && [ "$(has "$TMP/e.log" 'circular dependency')" = yes ] && echo yes || echo no)"
"$SERVER" --web /nonexistent --port 18502 >"$TMP/f.log" 2>&1 & P1=$!; wait_up 18502
t "missing web folder: API still works and a warning is printed" "$([ "$(has "$TMP/f.log" 'Warning')" = yes ] && curl -s http://127.0.0.1:18502/api/goals | grep -q goals && echo yes || echo no)"
kill $P1; wait $P1 2>/dev/null
(cd / && "$ROOT/$SERVER" --port 18502 >"$TMP/g.log" 2>&1 & echo $! > "$TMP/pid"); P1=$(cat "$TMP/pid"); wait_up 18502
t "started from another directory: data and web are found next to the executable" "$(curl -s http://127.0.0.1:18502/ | grep -q 'Smart Learning Path' && curl -s http://127.0.0.1:18502/api/goals | grep -q goals && echo yes || echo no)"
kill $P1 2>/dev/null; wait $P1 2>/dev/null

echo; echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
