#include "app.h"
#include "drv_loader.h"

// --- Terminal commands ---
static String formatUptime(uint32_t sec) {
  char b[40];
  snprintf(b, sizeof(b), "%lud %02luh %02lum %02lus", (unsigned long)(sec / 86400), (unsigned long)((sec / 3600) % 24), (unsigned long)((sec / 60) % 60), (unsigned long)(sec % 60));
  return String(b);
}

static String runCommand(String line) {
  line.trim();
  if (line.length() == 0) return "";
  int sp = line.indexOf(' ');
  String c = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? String("") : line.substring(sp + 1);
  arg.trim();
  c.toLowerCase();

  if (c == "help") return "help | version | uptime | heap | wifi | ls [path] | df | echo <text> | reboot\nscripts | drivers | run <name> | stop <name|all> | pub <topic> <value> | data <name>";
  if (c == "scripts") return luaeng_list_text();
  if (c == "drivers") return drv_list_text();
  if (c == "pub") {
    int sp2 = arg.indexOf(' ');
    if (sp2 < 0) return "usage: pub <topic> <value>";
    String tp = arg.substring(0, sp2), val = arg.substring(sp2 + 1);
    return luaeng_bus_publish(tp.c_str(), val.c_str()) ? String("published ") + tp : String("cannot publish (bad topic, too long or queue full)");
  }
  if (c == "data") return luaeng_storage_dump(arg.c_str());
  if (c == "run") return luaeng_run_file(arg.c_str()) ? String("started ") + arg : String("cannot run (need /scripts/") + arg + ".lua)";
  if (c == "stop") { if (arg == "all") { luaeng_stop_all(); return "stopping all"; } return luaeng_stop(arg.c_str()) ? String("stopping ") + arg : String("invalid name"); }
  if (c == "version") return String("firmware ") + FW_VERSION + "\nchip " + ESP.getChipModel() + " rev " + String(ESP.getChipRevision()) + "\nsdk " + ESP.getSdkVersion();
  if (c == "uptime") return formatUptime(uptimeSec());
  if (c == "heap") return String("free ") + String(ESP.getFreeHeap()) + " / total " + String(ESP.getHeapSize()) + " / min free " + String(ESP.getMinFreeHeap());
  if (c == "df") return String("fs_c ") + String((unsigned long)LittleFS.c.usedBytes()) + "/" + String((unsigned long)LittleFS.c.totalBytes()) + "  fs_d " + String((unsigned long)LittleFS.d.usedBytes()) + "/" + String((unsigned long)LittleFS.d.totalBytes()) + "  fs_e " + String((unsigned long)LittleFS.e.usedBytes()) + "/" + String((unsigned long)LittleFS.e.totalBytes());
  if (c == "echo") return arg;
  if (c == "reboot") { restartPending = true; return "Rebooting..."; }
  if (c == "wifi") {
    wifi_mode_t m = WiFi.getMode();
    String o = String("mode: ") + (m == WIFI_AP ? "AP" : (m == WIFI_STA ? "STA" : (m == WIFI_AP_STA ? "AP_STA" : "OFF")));
    o += "\nAP ip: " + WiFi.softAPIP().toString();
    if (WiFi.status() == WL_CONNECTED) o += "\nSTA ssid: " + WiFi.SSID() + "\nSTA ip: " + WiFi.localIP().toString() + "\nrssi: " + String(WiFi.RSSI());
    else o += "\nSTA: disconnected";
    return o;
  }
  if (c == "ls") {
    String p = arg.length() ? arg : String("/");
    if (!validPath(p)) return "invalid path";
    File d = LittleFS.open(p);
    if (!d || !d.isDirectory()) { if (d) d.close(); return "not a directory"; }
    String o;
    File f = d.openNextFile();
    while (f) {
      o += f.isDirectory() ? "[D] " : "    ";
      o += f.name();
      if (!f.isDirectory()) { o += "  "; o += String((unsigned long)f.size()); }
      o += "\n";
      f.close();
      f = d.openNextFile();
    }
    d.close();
    return o.length() ? o : String("(empty)");
  }
  return "Unknown command: " + c + " (type help)";
}

// السجل والأوامر (admin)
void setupTerminalApi() {
  // --- الطرفية (admin): قراءة السجل وإرسال الأوامر ---
  server.on("/terminal/log", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    uint32_t since = request->hasParam("since") ? strtoul(request->getParam("since")->value().c_str(), NULL, 10) : 0;
    char* tmp = (char*)malloc(LOG_SIZE + 1);
    if (!tmp) { request->send(500); return; }
    uint32_t total; logRead(since, tmp, &total);
    JsonDocument d;
    d["seq"] = total;
    d["text"] = (const char*)tmp;
    String o; serializeJson(d, o);
    free(tmp);
    request->send(200, "application/json", o);
  });

  server.on("/terminal/cmd", HTTP_POST, [](AsyncWebServerRequest *request){}, NULL,
  [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (!isAdminToken(request)) { if (index == 0) request->send(401); return; }
    if (!collectBody(request, data, len, index, total, 512)) return;
    JsonDocument d;
    if (deserializeJson(d, (const char*)request->_tempObject, total)) { request->send(400); return; }
    const char* c = d["cmd"];
    if (!c) { request->send(400); return; }
    String out = runCommand(String(c));
    JsonDocument r;
    r["out"] = out;
    String o; serializeJson(r, o);
    request->send(200, "application/json", o);
  });
}
