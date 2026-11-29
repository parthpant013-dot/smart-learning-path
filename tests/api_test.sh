#!/bin/sh
# End-to-end HTTP test: starts the real C server, calls it with curl, stops it.
# Run from the project root:  make api-test
PORT=${PORT:-18080}
SERVER=${SERVER:-./build/server}
BASE="http://127.0.0.1:$PORT"
LOG=$(mktemp)
"$SERVER" --port "$PORT" >"$LOG" 2>&1 &
PID=$!
trap 'kill $PID 2>/dev/null; rm -f "$LOG"' EXIT

i=0
until curl -s "$BASE/api/health" >/dev/null 2>&1; do
  i=$((i + 1))
  if [ "$i" -gt 50 ]; then echo "server did not start:"; cat "$LOG"; exit 1; fi
  sleep 0.1
done

pass=0; fail=0
# req NAME EXPECTED_CODE PATTERN METHOD PATH [BODY]
req() {
  name=$1; want=$2; pat=$3; method=$4; path=$5; body=$6
  if [ "${6+set}" = set ]; then
    out=$(curl -s -w '\n%{http_code}' -X "$method" -H 'Content-Type: application/json' -d "$body" "$BASE$path")
  else
    out=$(curl -s -w '\n%{http_code}' -X "$method" "$BASE$path")
  fi
  code=$(printf '%s\n' "$out" | tail -n 1)
  text=$(printf '%s\n' "$out" | sed '$d')
  if [ "$code" = "$want" ] && { [ -z "$pat" ] || printf '%s' "$text" | grep -q -- "$pat"; }; then
    pass=$((pass + 1)); echo "  [PASS] $name"
  else
    fail=$((fail + 1)); echo "  [FAIL] $name (got HTTP $code, wanted $want, pattern '$pat')"
  fi
}

echo "Data endpoints"
req "health"                     200 '"status":"ok"'            GET  /api/health
req "goals"                      200 '"machine-learning"'       GET  /api/goals
req "topics"                     200 '"linear-algebra"'         GET  /api/topics
req "graph"                      200 '"edges"'                  GET  /api/graph
req "topic detail"               200 '"all_prerequisites"'      GET  /api/topic/trees
req "unknown topic"              404 'topic_not_found'          GET  /api/topic/nope
req "unknown API route"          404 'not_found'                GET  /api/banana
req "web page is served"         200 'Smart Learning Path'      GET  /
req "stylesheet is served"       200 '--accent'                 GET  /css/style.css
req "graph library is served"    200 ''                         GET  /lib/cytoscape.min.js

echo "Recommendations"
req "complete plan"              200 '"status":"complete"'      POST /api/recommend '{"goal":"machine-learning","hours":120,"known":["prog-basics","calculus"]}'
req "plan has explanations"      200 '"why":"'                  POST /api/recommend '{"goal":"web-dev","hours":60}'
req "partial plan (tight time)"  200 '"status":"partial"'       POST /api/recommend '{"goal":"machine-learning","hours":10}'
req "zero hours"                 200 '"items":\[\]'             POST /api/recommend '{"goal":"dsa","hours":0}'
req "goal already known"         200 '"status":"already_known"' POST /api/recommend '{"goal":"dsa","hours":50,"known":["algorithm-design"]}'

echo "Invalid requests"
req "malformed JSON"             400 'bad_request'              POST /api/recommend '{oops'
req "missing goal"               400 "'goal'"                   POST /api/recommend '{"hours":5}'
req "unknown goal"               400 'Available goals'          POST /api/recommend '{"goal":"x","hours":5}'
req "negative hours"             400 'negative'                 POST /api/recommend '{"goal":"dsa","hours":-1}'
req "hours as text"              400 "'hours'"                  POST /api/recommend '{"goal":"dsa","hours":"lots"}'
req "unknown known topic"        400 'warp-drive'               POST /api/recommend '{"goal":"dsa","hours":5,"known":["warp-drive"]}'
req "empty body"                 400 'empty'                    POST /api/recommend ''
req "POST without Content-Length" 411 ''                         POST /api/recommend
req "empty JSON object"          400 "'goal'"                   POST /api/recommend '{}'
req "goal has wrong type"        400 "'goal'"                   POST /api/recommend '{"goal":["dsa"],"hours":5}'
req "JSON null / string body"    400 'valid JSON object'        POST /api/recommend 'null'
req "hours = true"               400 "'hours'"                  POST /api/recommend '{"goal":"dsa","hours":true}'
req "hours overflow (1e999)"     400 "'hours'"                  POST /api/recommend '{"goal":"dsa","hours":1e999}'
req "hours above maximum"        400 'too large'                POST /api/recommend '{"goal":"dsa","hours":100000.5}'
req "known is not an array"      400 "'known'"                  POST /api/recommend '{"goal":"dsa","hours":5,"known":"trees"}'
req "known contains __proto__"   400 '__proto__'                POST /api/recommend '{"goal":"dsa","hours":5,"known":["__proto__"]}'
req "duplicate known ids"        200 '"status"'                 POST /api/recommend '{"goal":"dsa","hours":20,"known":["trees","trees","prog-basics"]}'
req "fractional hours rounded"   200 '"budget_hours":2.5'       POST /api/recommend '{"goal":"dsa","hours":2.74}'
req "maximum hours accepted"     200 '"status":"complete"'      POST /api/recommend '{"goal":"web-dev","hours":100000}'
req "PATCH on recommend"         405 'method_not_allowed'       PATCH /api/recommend '{}'
req "DELETE on recommend"        405 'method_not_allowed'       DELETE /api/recommend '{}'
req "topic id with encoding"     404 'topic_not_found'          GET  /api/topic/trees%20
req "empty topic id"             404 'not_found'                GET  /api/topic/
req "GET on recommend"           405 'method_not_allowed'       GET  /api/recommend
req "POST on goals"              405 'method_not_allowed'       POST /api/goals '{}'
big=$(head -c 70000 /dev/zero | tr '\0' a)
req "oversized body"             413 'payload_too_large'        POST /api/recommend "{\"goal\":\"$big\"}"

# clean shutdown: SIGTERM must end the server with exit status 0 (under sanitizers this also reports leaks)
kill $PID; wait $PID; rc=$?
if [ "$rc" -eq 0 ]; then pass=$((pass + 1)); echo "  [PASS] clean shutdown (exit status 0)"; else fail=$((fail + 1)); echo "  [FAIL] shutdown exit status $rc"; cat "$LOG"; fi
trap 'rm -f "$LOG"' EXIT

echo; echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
