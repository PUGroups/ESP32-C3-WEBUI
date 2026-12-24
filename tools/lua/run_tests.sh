#!/usr/bin/env bash
# يبني محرك Lua على الحاسوب ويختبره: bash tools/lua/run_tests.sh <مسار ArduinoJson/src>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
AJ="$(cd "${1:?ArduinoJson/src path required}" && pwd)"
B="$(mktemp -d)"; trap 'rm -rf "$B"' EXIT
(cd "$B" && gcc -c -Os -w -DMAXCCALLS=60 "$ROOT"/lib/lua/src/*.c)
# نسخ المحرك إلى مجلد البناء كي تُستعمل ملفات host الوهمية بدل ملفات src المجاورة
cp "$ROOT"/src/{lua_engine.cpp,lua_engine.h,drv_loader.h,drv_api.h,drv_vm.h,drv_vm.cpp} "$ROOT/tools/lua/test_engine.cpp" "$B/"
g++ -std=gnu++17 -g -O1 -w -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0 \
  -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_PROGMEM=0 -I"$B" -I"$ROOT/tools/lua/host" -I"$AJ" -I"$ROOT/lib/lua/src" \
  "$B"/{test_engine,lua_engine,drv_vm}.cpp "$B"/*.o -lpthread -lm -o "$B/t"
"$B/t" "$ROOT"/drivers/apps/*.lua
