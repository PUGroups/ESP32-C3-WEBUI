#include "mqtt_ha.h"
#include "lua_engine.h"
#include "fs_router.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

#define HA_PREFIX    "homeassistant"
#define BUF_SIZE     1024
#define SCAN_MS      1000
#define TELEMETRY_MS 30000
#define SETTLE_MS    2000       // نتجاهل الأوامر فور الاشتراك: رسالة retained قديمة قد تعيد تشغيل الجهاز بلا نهاية
#define MAX_ONLINE   3          // = MAX_SCRIPTS

struct OutMsg { char topic[MQTT_TOPIC_LEN]; char data[MQTT_DATA_LEN]; bool retain; };
struct Cfg { bool en, disc, ctl; char host[65]; uint16_t port; char user[65], pass[65]; };

static Cfg cfg;
static char devId[20] = "", base[32] = "", devName[33] = "";
static WiFiClient net;
static PubSubClient mqc(net);
static QueueHandle_t outQ = nullptr;
static volatile bool taskOn = false, reloadReq = false, stopReq = false, stopSleep = false, stopped = false, isUp = false;
static const char* volatile st = "off";
static uint32_t subAt = 0, scanAt = 0, teleAt = 0, nextTry = 0, backoff = 0, forgetUntil = 0;
static uint32_t defHash[LUAENG_MQTT_ITEMS], valHash[LUAENG_MQTT_ITEMS];
static char online[MAX_ONLINE][32];
static char subbed[LUAENG_MQTT_SUBS][MQTT_TOPIC_LEN];
static portMUX_TYPE fMux = portMUX_INITIALIZER_UNLOCKED;
static char forgetName[25] = "", forgetting[25] = "";

bool mqttc_connected() { return isUp; }
const char* mqttc_state() { return st; }
const char* mqttc_base() { return base; }

bool mqttTopicMatch(const char* p, const char* t) {
  for (;;) {
    if (*p == '#') return true;
    if (*p == '+') { while (*t && *t != '/') t++; p++; }
    else { while (*p && *p != '/' && *p == *t) { p++; t++; } }
    if (!*p) return !*t;
    if (*p != '/') return false;
    if (!*t) return p[1] == '#';           // a/# يطابق a
    if (*t != '/') return false;
    p++; t++;
  }
}

bool mqttLoad(JsonDocument& d) {
  File f = LittleFS.open(MQTT_FILE, "r");
  if (!f || f.isDirectory()) { d.to<JsonObject>(); return false; }
  String s = f.readString(); f.close();
  if (deserializeJson(d, s) || !d.is<JsonObject>()) { d.to<JsonObject>(); return false; }
  return true;
}
static void loadCfg() {
  JsonDocument d; mqttLoad(d);
  memset(&cfg, 0, sizeof cfg);
  strncpy(cfg.host, d["host"] | "", sizeof(cfg.host) - 1);
  strncpy(cfg.user, d["user"] | "", sizeof(cfg.user) - 1);
  strncpy(cfg.pass, d["pass"] | "", sizeof(cfg.pass) - 1);
  cfg.port = d["port"] | 1883; cfg.disc = d["disc"] | true; cfg.ctl = d["ctl"] | true;
  cfg.en = (d["en"] | false) && cfg.host[0];
}

static uint32_t fnv(uint32_t h, const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; while (n--) { h ^= *b++; h *= 16777619u; } return h; }
static uint32_t fnvs(uint32_t h, const char* s) { return fnv(h, s, strlen(s) + 1); }
#define FNV0 2166136261u

// التسميات تُقص عند عدد بايتات ثابت، فقد ينقطع حرف عربي في منتصفه، وHome Assistant يرفض UTF-8 غير صالح
static void utf8Trim(char* s) {
  size_t n = strlen(s), i = n;
  while (i > 0 && (((uint8_t)s[i - 1]) & 0xC0) == 0x80) i--;
  if (i == 0) { if (n) s[0] = 0; return; }
  uint8_t c = (uint8_t)s[i - 1];
  size_t need = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
  if (!need || n - (i - 1) != need) s[i - 1] = 0;
}

static bool pub(const char* topic, const char* data, bool retain) { return mqc.publish(topic, data, retain); }
static bool pubBase(const char* sub, const char* data, bool retain) { char t[128]; snprintf(t, sizeof t, "%s/%s", base, sub); return pub(t, data, retain); }

// ---------- اكتشاف Home Assistant ----------
static void addDevice(JsonDocument& d) {
  d["~"] = base;
  JsonObject dev = d["dev"].to<JsonObject>();
  dev["ids"].add(devId); dev["name"] = devName; dev["mdl"] = "ESP32-C3 WebUI"; dev["mf"] = "PUGroups"; dev["sw"] = luaeng_fw_version();
  dev["cu"] = String("http://") + WiFi.localIP().toString() + "/";
}
static bool sendDiscovery(const char* comp, const char* obj, JsonDocument& d) {
  char topic[128]; snprintf(topic, sizeof topic, HA_PREFIX "/%s/%s/%s/config", comp, devId, obj);
  d["uniq_id"] = String(devId) + "_" + obj;
  addDevice(d);
  String s; serializeJson(d, s);
  if (strlen(topic) + s.length() + 12 > BUF_SIZE) { logPrintf("[mqtt] %s: discovery too large\n", obj); return true; }
  return pub(topic, s.c_str(), true);
}
static bool deviceDiscovery() {
  static const struct { const char *id, *name, *cls, *unit, *stcls; } S[] = {
    { "temp", "Chip temperature", "temperature", "°C", "measurement" }, { "rssi", "WiFi signal", "signal_strength", "dBm", "measurement" },
    { "heap", "Free memory", "data_size", "B", "measurement" }, { "uptime", "Uptime", "duration", "s", "total_increasing" } };
  for (auto& x : S) {
    JsonDocument d; d["name"] = x.name; d["stat_t"] = "~/state"; d["avty_t"] = "~/status"; d["ent_cat"] = "diagnostic";
    d["val_tpl"] = String("{{ value_json.") + x.id + " }}"; d["dev_cla"] = x.cls; d["unit_of_meas"] = x.unit; d["stat_cla"] = x.stcls;
    if (!sendDiscovery("sensor", x.id, d)) return false;
  }
  char t[96];
  if (cfg.ctl) {
    JsonDocument d; d["name"] = "Restart"; d["cmd_t"] = "~/cmd/restart"; d["avty_t"] = "~/status"; d["dev_cla"] = "restart"; d["ent_cat"] = "config";
    return sendDiscovery("button", "restart", d);
  }
  snprintf(t, sizeof t, HA_PREFIX "/button/%s/restart/config", devId);
  return pub(t, "", true);
}

// مفتاح السكريبت في المواضيع: name، وللّوحة الثانية وما بعدها name_p2...
static void itemKey(const LuaItem& w, char* out, size_t n) { if (w.ord) snprintf(out, n, "%s_p%u", w.script, w.ord + 1u); else snprintf(out, n, "%s", w.script); }

static const char* compOf(const LuaItem& w) {
  switch (w.type) {
    case LI_SWITCH: return cfg.ctl ? "switch" : "binary_sensor";
    case LI_SLIDER: return cfg.ctl ? "number" : "sensor";
    case LI_INPUT:  return cfg.ctl ? "text" : "sensor";
    case LI_BUTTON: return cfg.ctl ? "button" : nullptr;
    default: return "sensor";
  }
}
static bool itemDiscovery(LuaItem& w) {
  char key[32], obj[52]; itemKey(w, key, sizeof key); snprintf(obj, sizeof obj, "%s__%s", key, w.id);
  // تبديل «السماح بالتحكم» يغيّر نوع الكيان: احذف النوع الآخر كي لا يبقى كيان ميت
  const char* on = w.type == LI_SWITCH ? "switch" : w.type == LI_SLIDER ? "number" : w.type == LI_INPUT ? "text" : w.type == LI_BUTTON ? "button" : nullptr;
  if (on) {
    const char* other = !cfg.ctl ? on : w.type == LI_SWITCH ? "binary_sensor" : w.type == LI_BUTTON ? nullptr : "sensor";
    if (other) { char t[128]; snprintf(t, sizeof t, HA_PREFIX "/%s/%s/%s/config", other, devId, obj); if (!pub(t, "", true)) return false; }
  }
  const char* comp = compOf(w); if (!comp) return true;
  utf8Trim(w.label); utf8Trim(w.unit);
  JsonDocument d;
  d["name"] = w.label[0] ? w.label : w.id;
  String topic = String("~/ui/") + key + "/" + w.id;
  if (w.type != LI_BUTTON) d["stat_t"] = topic + "/state";
  if (cfg.ctl && (w.type == LI_SWITCH || w.type == LI_SLIDER || w.type == LI_INPUT || w.type == LI_BUTTON)) d["cmd_t"] = topic + "/set";
  JsonArray av = d["avty"].to<JsonArray>();
  av.add<JsonObject>()["t"] = "~/status";
  av.add<JsonObject>()["t"] = String("~/ui/") + w.script + "/avail";
  d["avty_mode"] = "all";
  if (w.type == LI_SWITCH) { d["pl_on"] = "true"; d["pl_off"] = "false"; }
  else if (w.type == LI_BUTTON) d["pl_prs"] = "true";
  else if (w.type == LI_INPUT && cfg.ctl) d["max"] = 40;
  else if (w.type == LI_SLIDER && cfg.ctl) {
    float r = w.mx - w.mn;
    d["min"] = w.mn; d["max"] = w.mx; d["step"] = r <= 5 ? 0.01 : r <= 50 ? 0.1 : 1.0; d["mode"] = "slider";
  }
  else if (w.type == LI_PROGRESS) d["unit_of_meas"] = "%";
  else if (w.type == LI_SENSOR) {
    if (w.unit[0]) { d["unit_of_meas"] = w.unit; d["stat_cla"] = strcmp(w.cls, "energy") ? "measurement" : "total_increasing"; }   // الطاقة عدّاد متراكم
    if (w.cls[0]) d["dev_cla"] = w.cls;
  }
  return sendDiscovery(comp, obj, d);
}

// القيمة محفوظة كنص JSON؛ في MQTT نرسل النص بلا علامات اقتباس
static bool itemState(const LuaItem& w) {
  bool none = !strcmp(w.val, "null") || !w.val[0];
  if (w.type == LI_BUTTON || (none && w.type != LI_SENSOR)) return true;
  JsonDocument d; const char* v = none ? "None" : w.val;            // None = «غير معروف» في Home Assistant
  if (w.val[0] == '"') { if (deserializeJson(d, w.val) || !d.is<const char*>()) return true; v = d.as<const char*>(); }
  char key[32], t[128]; itemKey(w, key, sizeof key);
  snprintf(t, sizeof t, "ui/%s/%s/state", key, w.id);
  return pubBase(t, v, true);
}

static void scanItems() {
  bool seen[MAX_ONLINE] = {};
  for (int i = 0; i < LUAENG_MQTT_ITEMS && mqc.connected(); i++) {
    LuaItem w;
    if (!luaeng_item(i, &w)) { defHash[i] = valHash[i] = 0; continue; }
    int k = -1, fr = -1;
    for (int j = 0; j < MAX_ONLINE; j++) { if (!strcmp(online[j], w.script)) k = j; else if (!online[j][0] && fr < 0) fr = j; }
    if (k < 0 && fr >= 0) {
      char t[64]; snprintf(t, sizeof t, "ui/%s/avail", w.script);
      if (pubBase(t, "online", true)) { snprintf(online[fr], sizeof online[fr], "%s", w.script); k = fr; }
    }
    if (k >= 0) seen[k] = true;
    uint32_t dh = fnv(FNV0, &w.type, 1); dh = fnv(dh, &w.ord, 1); dh = fnvs(dh, w.script); dh = fnvs(dh, w.id); dh = fnvs(dh, w.label);
    dh = fnv(dh, &w.mn, sizeof w.mn); dh = fnv(dh, &w.mx, sizeof w.mx); dh = fnvs(dh, w.unit); dh = fnvs(dh, w.cls); if (!dh) dh = 1;
    if (dh != defHash[i]) { if (cfg.disc && !itemDiscovery(w)) continue; defHash[i] = dh; valHash[i] = 0; }
    uint32_t vh = fnvs(FNV0, w.val); if (!vh) vh = 1;
    if (vh != valHash[i] && itemState(w)) valHash[i] = vh;
  }
  for (int j = 0; j < MAX_ONLINE; j++) if (online[j][0] && !seen[j]) {
    char t[64]; snprintf(t, sizeof t, "ui/%s/avail", online[j]);
    if (pubBase(t, "offline", true)) online[j][0] = 0;
  }
}

static void syncSubs() {
  char want[MQTT_TOPIC_LEN];
  for (int i = 0; i < LUAENG_MQTT_SUBS; i++) {
    if (!luaeng_mqtt_sub(i, want)) want[0] = 0;
    if (!strcmp(want, subbed[i])) continue;
    if (subbed[i][0]) {
      bool other = false;                                        // سكريبت آخر ما زال مشتركًا في الموضوع نفسه؟
      for (int j = 0; j < LUAENG_MQTT_SUBS; j++) if (j != i && !strcmp(subbed[j], subbed[i])) other = true;
      if (!other) mqc.unsubscribe(subbed[i]);
      subbed[i][0] = 0;
    }
    if (want[0] && mqc.subscribe(want)) strcpy(subbed[i], want);
  }
}

// ---------- الوارد ----------
static void onCommand(const char* rest, const char* data) {         // rest = <key>/<id>/set
  char key[32], id[16];
  const char* a = strchr(rest, '/'); if (!a || (size_t)(a - rest) >= sizeof key) return;
  const char* b = strchr(a + 1, '/'); if (!b || (size_t)(b - a - 1) >= sizeof id || strcmp(b, "/set")) return;
  memcpy(key, rest, a - rest); key[a - rest] = 0; memcpy(id, a + 1, b - a - 1); id[b - a - 1] = 0;
  for (int i = 0; i < LUAENG_MQTT_ITEMS; i++) {
    LuaItem w; char k[32];
    if (!luaeng_item(i, &w) || strcmp(w.id, id)) continue;
    itemKey(w, k, sizeof k); if (strcmp(k, key)) continue;
    JsonDocument d; String v;
    if (w.type == LI_BUTTON) v = "true";
    else if (w.type == LI_SWITCH) {
      if (!strcasecmp(data, "true") || !strcasecmp(data, "on") || !strcmp(data, "1")) v = "true";
      else if (!strcasecmp(data, "false") || !strcasecmp(data, "off") || !strcmp(data, "0")) v = "false";
      else return;
    } else if (w.type == LI_SLIDER) {
      char* e; double x = strtod(data, &e); if (e == data || *e || x != x) return;
      if (x < w.mn) x = w.mn; if (x > w.mx) x = w.mx;
      char n[24]; snprintf(n, sizeof n, "%.6g", x); v = n;
    } else if (w.type == LI_INPUT) { d.set(data); serializeJson(d, v); }
    else return;
    if (!luaeng_ui_event(w.panel, w.id, v.c_str())) logPrintf("[mqtt] command dropped: %s/%s\n", key, id);
    scanAt = millis() + 150; if (!scanAt) scanAt = 1;              // أعد نشر الحالة الجديدة سريعًا
    return;
  }
}
static void onMessage(char* tp, uint8_t* pl, unsigned int len) {
  char topic[128], data[MQTT_DATA_LEN];                             // ننسخ أولًا: النشر يعيد استعمال المخزن نفسه
  if (strlen(tp) >= sizeof topic) return;
  strcpy(topic, tp);
  if (forgetting[0] && !strncmp(topic, HA_PREFIX "/", sizeof(HA_PREFIX))) {
    if (!len) return;
    char* obj = strstr(topic, devId); if (!obj) return; obj += strlen(devId) + 1;
    char* sep = strstr(obj, "__"); if (!sep) return;
    size_t fl = strlen(forgetting), kl = sep - obj;
    bool mine = !strncmp(obj, forgetting, fl) && (kl == fl || (obj[fl] == '_' && obj[fl + 1] == 'p' && isdigit((uint8_t)obj[fl + 2]) && kl <= fl + 4));
    if (!mine) return;
    pub(topic, "", true);                                           // حمولة فارغة retained = حذف الكيان
    char* end = strchr(sep, '/'); if (end) *end = 0;
    char t[128]; snprintf(t, sizeof t, "ui/%.*s/%s/state", (int)kl, obj, sep + 2); pubBase(t, "", true);
    return;
  }
  if (len >= sizeof data) { logPrintf("[mqtt] message too long (max %d)\n", MQTT_DATA_LEN - 1); return; }
  memcpy(data, pl, len); data[len] = 0;
  size_t bl = strlen(base);
  if (cfg.ctl && !strncmp(topic, base, bl) && topic[bl] == '/') {
    const char* r = topic + bl + 1;
    bool cmd = !strcmp(r, "cmd/restart") || (!strncmp(r, "ui/", 3) && strlen(r) > 7 && !strcmp(r + strlen(r) - 4, "/set"));
    if (cmd) {
      if (millis() - subAt < SETTLE_MS) return;
      if (r[0] == 'c') { if (!strcmp(data, "PRESS")) mqttRestartRequested(); }
      else onCommand(r + 3, data);
      return;
    }
  }
  luaeng_mqtt_in(topic, data);
}

// ---------- الاتصال ----------
static void goDown(const char* why) { isUp = false; st = why; }
static bool tryConnect() {
  if (strcmp(st, "bad_login") && strcmp(st, "unreachable") && strcmp(st, "error")) st = "connecting";
  char will[48]; snprintf(will, sizeof will, "%s/status", base);
  mqc.setServer(cfg.host, cfg.port);
  if (!mqc.connect(devId, cfg.user[0] ? cfg.user : nullptr, cfg.user[0] ? cfg.pass : nullptr, will, 1, true, "offline")) {
    int c = mqc.state();
    const char* why = (c == MQTT_CONNECT_BAD_CREDENTIALS || c == MQTT_CONNECT_UNAUTHORIZED) ? "bad_login" : c < 0 ? "unreachable" : "error";
    if (strcmp(st, why)) logPrintf("[mqtt] %s:%u %s (%d)\n", cfg.host, cfg.port, why, c);      // مرة لكل سبب، لا كل محاولة
    goDown(why);
    backoff = backoff ? (backoff >= 32000 ? 60000 : backoff * 2) : 4000;
    nextTry = millis() + backoff;
    return false;
  }
  backoff = 0;
  memset(defHash, 0, sizeof defHash); memset(valHash, 0, sizeof valHash); memset(online, 0, sizeof online); memset(subbed, 0, sizeof subbed);
  pub(will, "online", true);
  if (cfg.disc) deviceDiscovery();
  if (cfg.ctl) {
    char t[48];
    snprintf(t, sizeof t, "%s/ui/+/+/set", base); mqc.subscribe(t);
    snprintf(t, sizeof t, "%s/cmd/restart", base); mqc.subscribe(t);
  }
  subAt = millis(); teleAt = scanAt = millis();
  isUp = true; st = "connected";
  logPrintf("[mqtt] connected to %s:%u as %s\n", cfg.host, cfg.port, devId);
  return true;
}
static void drainOut() {
  OutMsg m;
  while (mqc.connected() && xQueueReceive(outQ, &m, 0) == pdTRUE) pub(m.topic, m.data, m.retain);
}
static bool due(uint32_t at) { return (int32_t)(millis() - at) >= 0; }

static void mqttTask(void*) {
  mqc.setBufferSize(BUF_SIZE); mqc.setCallback(onMessage); mqc.setKeepAlive(30); mqc.setSocketTimeout(5);
  loadCfg();
  for (;;) {
    if (stopReq) {
      if (cfg.en && stopSleep && !mqc.connected() && WiFi.status() == WL_CONNECTED) tryConnect();
      if (mqc.connected()) {
        drainOut(); scanItems();
        if (!stopSleep) pubBase("status", "offline", true);
        mqc.disconnect();
      }
      isUp = false; stopped = true;
      for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (reloadReq) {
      reloadReq = false;
      if (mqc.connected()) { pubBase("status", "offline", true); mqc.disconnect(); }
      goDown("off"); loadCfg(); backoff = 0; nextTry = millis();
    }
    if (!cfg.en) { goDown("off"); vTaskDelay(pdMS_TO_TICKS(200)); continue; }
    if (WiFi.status() != WL_CONNECTED) { if (isUp) mqc.disconnect(); goDown("no_wifi"); nextTry = millis(); vTaskDelay(pdMS_TO_TICKS(300)); continue; }
    if (!mqc.connected()) {
      if (isUp) { logPrintf("[mqtt] connection lost\n"); goDown("connecting"); nextTry = millis() + 1000; }
      if (!due(nextTry) || !tryConnect()) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    }
    mqc.loop();
    drainOut();
    if (due(scanAt)) { scanAt = millis() + SCAN_MS; syncSubs(); scanItems(); }
    if (due(teleAt)) {
      teleAt = millis() + TELEMETRY_MS;
      JsonDocument d; mqttTelemetry(d); String s; serializeJson(d, s); pubBase("state", s.c_str(), true);
    }
    if (!forgetting[0]) {
      portENTER_CRITICAL(&fMux); strcpy(forgetting, forgetName); forgetName[0] = 0; portEXIT_CRITICAL(&fMux);
      if (forgetting[0]) {
        char t[96]; snprintf(t, sizeof t, HA_PREFIX "/+/%s/+/config", devId); mqc.subscribe(t);
        forgetUntil = millis() + 3000;
      }
    } else if (due(forgetUntil)) {
      char t[96]; snprintf(t, sizeof t, HA_PREFIX "/+/%s/+/config", devId); mqc.unsubscribe(t);
      snprintf(t, sizeof t, "ui/%s/avail", forgetting); pubBase(t, "", true);
      forgetting[0] = 0;
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}
static void startTask() {
  if (taskOn) return;
  if (!outQ) outQ = xQueueCreate(8, sizeof(OutMsg));
  if (!outQ) return;
  taskOn = true;
  xTaskCreate(mqttTask, "mqtt", 7168, NULL, 1, NULL);
}

void mqttc_begin(const char* name) {
  snprintf(devId, sizeof devId, "esp32c3_%06x", (unsigned)((ESP.getEfuseMac() >> 24) & 0xFFFFFF));
  snprintf(base, sizeof base, "esp32c3/%s", devId + 8);
  strncpy(devName, name, sizeof(devName) - 1);
  JsonDocument d; mqttLoad(d);
  if (d["en"] | false) startTask();
}
void mqttc_reload() {
  if (taskOn) { reloadReq = true; return; }
  JsonDocument d; mqttLoad(d);
  if (d["en"] | false) startTask();
}
void mqttc_shutdown(bool sleeping, uint32_t maxMs) {
  if (!taskOn) return;
  stopSleep = sleeping; stopReq = true;
  for (uint32_t t0 = millis(); !stopped && millis() - t0 < maxMs;) delay(10);
}
void mqttc_forget(const char* s) {
  if (!taskOn) return;
  portENTER_CRITICAL(&fMux); strncpy(forgetName, s, sizeof(forgetName) - 1); portEXIT_CRITICAL(&fMux);
}
bool mqttc_publish(const char* topic, const char* data, bool retain) {
  if (!outQ || !taskOn) return false;
  OutMsg m = {}; m.retain = retain;
  if (strlen(topic) >= sizeof m.topic || strlen(data) >= sizeof m.data) return false;
  strcpy(m.topic, topic); strcpy(m.data, data);
  return xQueueSend(outQ, &m, 0) == pdTRUE;
}
