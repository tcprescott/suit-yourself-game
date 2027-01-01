#!/bin/bash
# Tests wss addresses, with made-up certificates. Usage: tls.sh MBEDTLS_SOURCE
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
mbedtls=$(cd "$1" && pwd)
work=$(mktemp -d)
proxy=
trap '[ -z "$proxy" ] || kill "$proxy" 2>/dev/null; rm -rf "$work"' EXIT
mkdir "$work/src"
cat >"$work/src/CMakeLists.txt" <<END
cmake_minimum_required(VERSION 3.16)
project(tls_test C CXX)
set(ENABLE_PROGRAMS OFF CACHE BOOL "")
set(ENABLE_TESTING OFF CACHE BOOL "")
add_subdirectory("$mbedtls" mbedtls EXCLUDE_FROM_ALL)
set(NETPLAY_MBEDTLS "mbedtls;mbedx509;mbedcrypto" CACHE STRING "")
set(NETPLAY_TESTS ON CACHE BOOL "")
add_subdirectory("$here/.." netplay)
END
cmake -S "$work/src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$work/build" --parallel --target netplay_tests >"$work/build.log" 2>&1 || { tail -30 "$work/build.log"; exit 1; }
for ca in ca other; do
  openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout "$work/$ca.key" -out "$work/$ca.pem" \
    -days 2 -subj "/CN=Test $ca" -addext basicConstraints=critical,CA:TRUE 2>/dev/null
done
openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout "$work/server.key" -out "$work/server.csr" -subj /CN=localhost 2>/dev/null
openssl x509 -req -in "$work/server.csr" -CA "$work/ca.pem" -CAkey "$work/ca.key" -CAcreateserial -days 2 \
  -extfile <(echo subjectAltName=DNS:localhost) -out "$work/server.pem" 2>/dev/null
port=${PORT:-24601}
python3 "$here/tls_proxy.py" "$port" "$work/server.pem" "$work/server.key" >"$work/versions" 2>/dev/null &
proxy=$!
sleep 1
"$(find "$work/build" -name netplay_tests -type f)" --tls "$port" "$work/ca.pem" "$work/other.pem"
[ "$(sort -u "$work/versions")" = TLSv1.3 ] || { echo "not TLS 1.3: $(cat "$work/versions")"; exit 1; }
echo "TLS 1.3        ok"
