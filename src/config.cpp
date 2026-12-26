#include "app.h"
#include "mqtt_ha.h"

SemaphoreHandle_t cfgMux = nullptr;
char localhost[40] = "";
char internethost[33] = "";
char pinreset[33] = "";

// --- JSON Engines (Optimized for ArduinoJson 7) ---

bool updateOrCreateJson(const char* filePath, const char* path, const char* newValue) {
  if (!path || !newValue || strlen(newValue) > MAX_VALUE_LEN) return false;
  CfgLock _lk;

  JsonDocument doc;
  File file = LittleFS.open(filePath, "r");
  if (file) {
    if (!file.isDirectory()) deserializeJson(doc, file);
    file.close();
  }

  if (!doc.is<JsonArray>()) doc.to<JsonArray>();
  JsonVariant current = doc.as<JsonArray>();

  char temp[192];
  strlcpy(temp, path, sizeof(temp));
  char* sp = nullptr;
  char* token = strtok_r(temp, ".", &sp);
  
  while (token) {
    if (strcmp(token, "newAry") == 0) {
      if (!current.is<JsonArray>()) return false;
      current = current.as<JsonArray>().add<JsonArray>();
    } else if (strcmp(token, "newObj") == 0) {
      if (!current.is<JsonArray>()) return false;
      current = current.as<JsonArray>().add<JsonObject>();
    } else if (strstr(token, "_obj") || strstr(token, "_Obj")) {
      int idx = atoi(token);
      if (idx < 0 || !current.is<JsonArray>()) return false;
      current = current.as<JsonArray>()[idx];
    } else if (token[strlen(token) - 1] == '-') {
      token[strlen(token) - 1] = 0;
      if (!current[token].is<JsonArray>()) current[token].to<JsonArray>();
      current = current[token];
    } else {
      if (!current[token].is<JsonObject>()) current[token].to<JsonObject>();
      current = current[token];
    }
    token = strtok_r(NULL, ".", &sp);
  }
  
  current.set(newValue);
  // كتابة ذرّية: ملف مؤقت ثم rename (انقطاع الكهرباء لا يفسد الملف)
  String tmp = String(filePath) + ".tmp";
  File fileW = LittleFS.open(tmp, "w");
  if (!fileW) return false;
  size_t w = serializeJsonPretty(doc, fileW);
  fileW.close();
  if (w == 0) { LittleFS.remove(tmp); return false; }
  if (!LittleFS.rename(tmp, filePath)) { LittleFS.remove(tmp); return false; }   // rename يستبدل القديم دفعة واحدة؛ لا نحذفه قبلها
  return true;
}

// كتابة نص كاملًا بالطريقة الذرّية نفسها
bool writeFileAtomic(const char* path, const char* d, size_t n) {
  CfgLock _lk;
  String tmp = String(path) + ".tmp";
  File f = LittleFS.open(tmp, "w");
  if (!f) return false;
  size_t w = f.write((const uint8_t*)d, n);
  f.close();
  if (w != n || !LittleFS.rename(tmp, path)) { LittleFS.remove(tmp); return false; }
  return true;
}
bool writeJsonAtomic(const char* path, JsonVariantConst v) {
  String s; serializeJson(v, s);
  return s.length() && writeFileAtomic(path, s.c_str(), s.length());
}

bool getJson(const char* filePath, const char* path, char* outValue, size_t outValueSize) {
  CfgLock _lk;
  if (!LittleFS.exists(filePath)) return false;
  JsonDocument doc;
  File file = LittleFS.open(filePath, "r");
  if (!file || file.isDirectory()) { if (file) file.close(); return false; }
  DeserializationError err = deserializeJson(doc, file);
  file.close();
  if (err) return false;

  JsonVariant current = doc.as<JsonArray>();
  char temp[192];
  strlcpy(temp, path, sizeof(temp));
  char* sp = nullptr;
  char* token = strtok_r(temp, ".", &sp);
  
  while (token) {
    if (strstr(token, "_obj") || strstr(token, "_Obj")) {
      int idx = atoi(token);
      if (idx < 0 || !current.is<JsonArray>()) return false;
      current = current.as<JsonArray>()[idx];
    } else {
      current = current[token];
    }
    if (current.isNull()) return false;
    token = strtok_r(NULL, ".", &sp);
  }

  if (!current.is<const char*>()) return false;
  strlcpy(outValue, current.as<const char*>(), outValueSize);
  return true;
}

// --- الشبكات المحفوظة (STA): /wifi_nets.json = [{"ssid":..,"pass":..}] بحد أقصى MAX_NETS ---
void loadNets(JsonDocument& d) {
  CfgLock _lk;
  File f = LittleFS.open(NETS_FILE, "r");
  if (f) { deserializeJson(d, f); f.close(); }
  if (!d.is<JsonArray>()) d.to<JsonArray>();
  if (d.as<JsonArray>().size() == 0) {          // ترقية من الإعداد القديم (شبكة واحدة)
    char s[33] = "", p[65] = "";
    getJson("/settings.json", "0_Obj.wifi.ssid", s, sizeof(s)); getJson("/settings.json", "0_Obj.wifi.pass", p, sizeof(p));
    if (*s) { JsonObject o = d.as<JsonArray>().add<JsonObject>(); o["ssid"] = s; o["pass"] = p; }
  }
}

// --- System Initialization ---

void seedDefaultFiles() {
  CfgLock _lk;
  if (!LittleFS.exists("/users.json")) {
    char ha[97], hu[97];
    updateOrCreateJson("/users.json", "newObj.username", "admin");
    if (hashPassword("admin123", ha, sizeof(ha))) updateOrCreateJson("/users.json", "0_Obj.password", ha);
    updateOrCreateJson("/users.json", "newObj.username", "user");
    if (hashPassword("user123", hu, sizeof(hu))) updateOrCreateJson("/users.json", "1_Obj.password", hu);
  }

  if (!LittleFS.exists("/settings.json")) {
    updateOrCreateJson("/settings.json", "newObj.localhost", "esp32.local");
    updateOrCreateJson("/settings.json", "0_Obj.internethost", "api.esp-controller.io");
    updateOrCreateJson("/settings.json", "0_Obj.pinreset", "9");
    updateOrCreateJson("/settings.json", "0_Obj.wifi.mode", "AP");
    updateOrCreateJson("/settings.json", "0_Obj.wifi.ssid", "ESP32_STA");
    updateOrCreateJson("/settings.json", "0_Obj.wifi.pass", "12345678");
    updateOrCreateJson("/settings.json", "0_Obj.wifi.ap_ssid", "ESP32_AP");
    updateOrCreateJson("/settings.json", "0_Obj.wifi.ap_pass", "12345678");
  }
}

void loadsetting() {
  Serial.begin(115200);
  logPrintf("Boot %s\n", FW_VERSION);
  if (!cfgMux) cfgMux = xSemaphoreCreateRecursiveMutex();
  if (!LittleFS.begin(true)) {
    logPrintf("LittleFS mount failed\n");
    return;
  }

  seedDefaultFiles();
  getJson("/settings.json", "0_Obj.localhost", localhost, sizeof(localhost));
  getJson("/settings.json", "0_Obj.internethost", internethost, sizeof(internethost));
  getJson("/settings.json", "0_Obj.pinreset", pinreset, sizeof(pinreset));
  applyWiFi();
  
}

static bool cleanText(const char* s, size_t max) { size_t n = strlen(s); if (n > max) return false; for (; *s; s++) if ((unsigned char)*s < 0x20) return false; return true; }
// يتحقق من إعدادات MQTT وينسخ الحقول المعروفة فقط. pass غير موجود = أبقِ الحالية
bool mqttClean(JsonObjectConst in, JsonDocument& out) {
  JsonDocument old; mqttLoad(old);
  const char* host = in["host"] | ""; const char* user = in["user"] | "";
  const char* pass = in["pass"].is<const char*>() ? in["pass"].as<const char*>() : (old["pass"] | "");
  long port = in["port"] | 1883L; bool en = in["en"] | false;
  if (!cleanText(host, 64) || strchr(host, ' ') || strchr(host, '/') || !cleanText(user, 64) || !cleanText(pass, 64) || port < 1 || port > 65535 || (en && !*host)) return false;
  out["en"] = en; out["host"] = host; out["port"] = port; out["user"] = user; out["pass"] = *user ? pass : "";
  out["disc"] = in["disc"] | true; out["ctl"] = in["ctl"] | true;
  return true;
}
