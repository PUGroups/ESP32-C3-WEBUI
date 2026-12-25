#!/usr/bin/env bash
# يبني محرك Lua وعميل MQTT على الحاسوب ويختبرهما: bash tools/lua/run_tests.sh <ArduinoJson/src> <pubsubclient/src>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
AJ="$(cd "${1:?ArduinoJson/src path required}" && pwd)"
PS="$(cd "${2:?pubsubclient/src path required}" && pwd)"
B="$(mktemp -d)"; trap 'rm -rf "$B"' EXIT
(cd "$B" && gcc -c -Os -w -DMAXCCALLS=60 "$ROOT"/lib/lua/src/*.c)
# نسخ المصادر إلى مجلد البناء كي تُستعمل ملفات host الوهمية بدل ملفات src المجاورة
cp "$ROOT"/src/{lua_engine.cpp,lua_engine.h,mqtt_ha.cpp,mqtt_ha.h,history.cpp,history.h,drv_loader.h,drv_api.h,drv_vm.h,drv_vm.cpp} "$ROOT"/tools/lua/test_{engine,mqtt}.cpp "$B/"
CXX=(g++ -std=gnu++17 -g -O1 -w -DESP32 -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0
  -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_PROGMEM=0 -I"$B" -I"$ROOT/tools/lua/host" -I"$AJ" -I"$PS" -I"$ROOT/lib/lua/src")
mkdir "$B/o"
for f in lua_engine mqtt_ha history drv_vm; do "${CXX[@]}" -c "$B/$f.cpp" -o "$B/o/$f.o"; done
"${CXX[@]}" -c "$PS/PubSubClient.cpp" -o "$B/o/psc.o"
"${CXX[@]}" "$B/test_engine.cpp" "$B"/o/*.o "$B"/*.o -lpthread -lm -o "$B/t"
"${CXX[@]}" "$B/test_mqtt.cpp" "$B"/o/*.o "$B"/*.o -lpthread -lm -o "$B/m"
"$B/t" "$ROOT"/drivers/apps/*.lua
echo '{"private":true}' > "$B/package.json"
(cd "$B" && npm install --silent --no-audit --no-fund aedes@0.51.3)
node "$ROOT/tools/lua/test_mqtt.mjs" "$B/m" "$B"

# البرنامج الكامل (main.cpp وكل src) مع خادم HTTP حقيقي وعتاد وهمي (host_fw). يحتاج libssl-dev
FW=(g++ -std=gnu++17 -g -O1 -w -DESP32 -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0
  -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_PROGMEM=0 -I"$ROOT/tools/lua/host_fw" -I"$ROOT/tools/lua/host" -I"$ROOT/src" -I"$AJ" -I"$PS" -I"$ROOT/lib/lua/src")
mkdir "$B/fw"
for f in "$ROOT"/src/*.cpp "$ROOT/tools/lua/test_fw.cpp" "$PS/PubSubClient.cpp"; do "${FW[@]}" -c "$f" -o "$B/fw/$(basename "$f").o"; done
g++ "$B"/fw/*.o "$B"/*.o -lcrypto -lpthread -lm -o "$B/firmware"
node "$ROOT/tools/lua/test_fw.mjs" "$B/firmware"
