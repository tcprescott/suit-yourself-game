#!/bin/bash
# report_shot.sh WII BUILD OUT: builds report_shot and runs it, on Linux.
#   WII    a WiiCompiled folder that setup.sh patched
#   BUILD  its CMake build folder, with libSDL3.a, libimgui.a and mkw_platform built
#   OUT    a folder for the program, its data and the pictures
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); build=$(realpath "$2"); mkdir -p "$3"; out=$(realpath "$3")
clang++ -std=c++20 -O1 -g -DTARGET_PC -I "$here/../runtime/include" -I "$wii/runtime/include" -I "$wii/runtime/netplay/include" \
    -I "$wii/runtime/community/include" -I "$wii/runtime/boardeditor/include" -I "$wii/aurora-main/include" -I "$wii/runtime/third_party/toml11" \
    -I "$here/../../libs/community/include" -I "$here/../../libs/boardfile/include" \
    -I "$wii/runtime/community/miniz" -I "$build/community/miniz" -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -I "$build/_deps/sdl-src/include" -I "$build/_deps/imgui-src" \
    "$here/report_shot.cpp" "$here/../runtime/src/fs_report_text.cpp" "$here/../runtime/src/fs_menu.cpp" \
    "$here/../../libs/community/src/gzip.cpp" -o "$out/report_shot" \
    "$build/community/libcommunity_miniz.a" "$build/boardeditor/libboardeditor.a" "$build/aurora-build/extern/libimgui.a" "$build/libmkw_platform.a" \
    "$build/_deps/sdl-build/libSDL3.a" -lfreetype -lpthread -ldl -lm
rm -rf "$out/data" && mkdir -p "$out/data" "$out/pictures"
# A stand-in for the inbox: it writes down what arrives, and says "full" when the description is "full". "closed" is no inbox at all.
cd "$out" && rm -f port
python3 - >"$out/port" <<'END' &
import gzip, http.server, json
class Inbox(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        facts, packed = body.split(b"\n", 1)
        open("arrived", "wb").write(body)
        open("unpacked", "wb").write(gzip.decompress(packed))
        what = json.loads(facts)["what"]
        status, answer = {"full": (503, b'{"problem":"full"}'), "closed": (404, b"not found\n")}.get(what, (201, b'{"number":"K7M2QX"}'))
        self.send_response(status)
        self.end_headers()
        self.wfile.write(answer)
    def log_message(self, *_): pass
server = http.server.HTTPServer(("127.0.0.1", 0), Inbox)
print(server.server_port, flush=True)
server.serve_forever()
END
trap "kill $!" EXIT
until [ -s "$out/port" ]; do sleep 0.1; done
no_proxy=127.0.0.1 FS_REPORT_SERVER="http://127.0.0.1:$(cat "$out/port")/report" \
    USER=zaphod HOME=/home/zaphod XDG_DATA_HOME="$out/data" "$out/report_shot" "$out/data" "$out/pictures"
