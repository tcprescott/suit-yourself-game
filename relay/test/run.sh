#!/bin/bash
# Runs the relay on this computer and plays the C++ client's tests against it.
# Nothing is sent to Cloudflare. Usage: test/run.sh [netplay_tests]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tests=${1:-}
work=$(mktemp -d)
relay=
finish() {
  [ -z "$relay" ] || { pkill -TERM -P "$relay" || true; kill "$relay" 2>/dev/null || true; wait "$relay" 2>/dev/null || true; }
  rm -rf "$work"
}
trap finish EXIT
if [ -z "$tests" ]; then
  cmake -S "$here/../../libs/netplay" -B "$work/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
  cmake --build "$work/build" --parallel >/dev/null
  tests=$work/build/netplay_tests
fi
port=${PORT:-8787}
cd "$here/.."
export WRANGLER_SEND_METRICS=false
node_modules/.bin/wrangler dev --config test/wrangler.jsonc --port "$port" --ip 127.0.0.1 \
  --persist-to "$work/state" --show-interactive-dev-session=false >"$work/log" 2>&1 &
relay=$!
for _ in $(seq 120); do
  curl -s --noproxy 127.0.0.1 -o /dev/null "http://127.0.0.1:$port/" && break
  kill -0 "$relay" 2>/dev/null || { cat "$work/log"; exit 1; }
  sleep 0.5
done
result=0
running=()
node --test test/words.test.mjs test/network.test.mjs >"$work/words" || { cat "$work/words"; result=1; }
node test/smoke.mjs "http://127.0.0.1:$port" &
running+=($!)
for name in rooms sending phones "coming back" features "room list" watchers quiet match "slow match" "drop out" "host leaves" "hostile input"; do
  "$tests" --relay "$port" "$name" &
  running+=($!)
done
for one in "${running[@]}"; do wait "$one" || result=1; done
sleep 1
grep 'usage ' "$work/log" || { echo "No usage counts were written"; result=1; }
# The hostile input breaks the WebSocket rules, and wrangler reports each one.
if grep 'rror' "$work/log" | grep -v 'protocol error\|Request was cancelled\|undici'; then result=1; fi
exit $result
