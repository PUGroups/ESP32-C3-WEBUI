#include "history.h"
#include "lua_engine.h"
#include "fs_router.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <cmath>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#define MAX_SERIES 12
#define SAMPLE_MS  5000
#define SAVE_EVERY 12                    // نقطة = ساعة: نحو 24 كتابة صغيرة يوميًا لكل حساس
#define MAGIC      0x31534948u           // "HIS1"
#define NO_SLOT    0u

struct Series {
  char key[44], script[24], label[24], unit[12];
  float* v;                              // حلقة: head = موضع الكتابة التالي
  uint16_t head, count, unsaved, n;
  uint32_t slot;                         // رقم آخر نقطة (الوقت/300)، أو عدّاد إن لم يُضبط الوقت
  bool timed;                            // slot وقت حقيقي
  uint32_t seenAt; float sum;
};
struct Hdr { uint32_t magic, slot; uint16_t count; uint8_t timed, pad; };

static Series S[MAX_SERIES];
static SemaphoreHandle_t mux = nullptr;
static uint32_t sampleAt = 0, slotAt = 0, curSlot = NO_SLOT;
static bool curTimed = false, sntpAsked = false;

static uint32_t realNow() { time_t t = time(nullptr); return t > 1700000000 ? (uint32_t)t : 0; }
uint32_t (*history_now)() = realNow;

static String pathOf(const char* key) { return String(HIST_DIR) + "/" + key + ".bin"; }
static float at(const Series& s, int i) { return s.v[(s.head + HIST_POINTS - s.count + i) % HIST_POINTS]; }   // 0 = الأقدم
static void push(Series& s, float x) { s.v[s.head] = x; s.head = (s.head + 1) % HIST_POINTS; if (s.count < HIST_POINTS) s.count++; }

static void save(Series& s) {
  if (!s.unsaved || !s.count) return;
  if (!LittleFS.exists(HIST_DIR)) LittleFS.mkdir(HIST_DIR);
  String p = pathOf(s.key), tmp = p + ".tmp";
  File f = LittleFS.open(tmp, "w"); if (!f) return;
  Hdr h = { MAGIC, s.slot, s.count, (uint8_t)s.timed, 0 };
  size_t w = f.write((const uint8_t*)&h, sizeof h);
  for (int i = 0; i < s.count; i++) { float x = at(s, i); w += f.write((const uint8_t*)&x, sizeof x); }
  f.close();
  if (w != sizeof h + s.count * sizeof(float) || !LittleFS.rename(tmp, p)) { LittleFS.remove(tmp); return; }
  s.unsaved = 0;
}
static void load(Series& s) {
  File f = LittleFS.open(pathOf(s.key), "r");
  if (!f || f.isDirectory()) return;
  uint8_t buf[256]; Hdr h;
  if (f.read((uint8_t*)&h, sizeof h) != sizeof h || h.magic != MAGIC || h.count > HIST_POINTS || f.size() != sizeof h + h.count * sizeof(float)) { f.close(); return; }
  int left = h.count;
  while (left > 0) {
    int k = left > (int)(sizeof buf / 4) ? (int)(sizeof buf / 4) : left;
    if (f.read(buf, k * 4) != (size_t)k * 4) break;
    for (int i = 0; i < k; i++) { float x; memcpy(&x, buf + i * 4, 4); push(s, x); }
    left -= k;
  }
  f.close();
  s.slot = h.slot; s.timed = h.timed;
}

// يضيف متوسط الفترة. مع وقت حقيقي تُملأ الفترات الفائتة بفراغ؛ وبدونه تُضاف النقاط متتالية
static void commit(Series& s, uint32_t slot, bool timed) {
  if (!s.n) return;
  float avg = s.sum / s.n; s.sum = 0; s.n = 0;
  if (timed && s.timed && s.count) {
    if (slot == s.slot) { s.v[(s.head + HIST_POINTS - 1) % HIST_POINTS] = avg; s.unsaved++; return; }   // إعادة تشغيل داخل الفترة نفسها
    if (slot > s.slot) for (uint32_t g = slot - s.slot - 1, i = 0; i < g && i < HIST_POINTS; i++) push(s, NAN);
  }
  push(s, avg);
  if (timed) { s.slot = slot; s.timed = true; } else { s.slot++; s.timed = false; }
  if (++s.unsaved >= SAVE_EVERY) save(s);
}

static Series* seriesFor(const LuaItem& w) {
  char key[44]; snprintf(key, sizeof key, "%s__%s", w.script, w.id);
  Series* s = nullptr;
  for (auto& x : S) if (x.v && !strcmp(x.key, key)) s = &x;
  if (!s) {
    for (auto& x : S) if (!x.v) { s = &x; break; }
    if (!s) {                                                    // امتلأت: أخرج ما لم يعد سكريبته يعمل
      for (auto& x : S) if (millis() - x.seenAt > 3 * SAMPLE_MS && (!s || (int32_t)(x.seenAt - s->seenAt) < 0)) s = &x;
      if (!s) return nullptr;
      save(*s);
    }
    float* v = s->v ? s->v : (float*)malloc(HIST_POINTS * sizeof(float));
    if (!v) return nullptr;
    memset(s, 0, sizeof *s); s->v = v;
    strcpy(s->key, key); strcpy(s->script, w.script);
    load(*s);
  }
  strcpy(s->label, w.label[0] ? w.label : w.id); strcpy(s->unit, w.unit);
  s->seenAt = millis();
  return s;
}
static bool sampleAll() {
  bool any = false; LuaItem w;
  for (int i = 0; i < LUAENG_MQTT_ITEMS; i++) {
    if (!luaeng_item(i, &w) || w.type != LI_SENSOR) continue;
    any = true;
    char* e; float x = strtof(w.val, &e);
    if (e == w.val || *e || !std::isfinite(x)) continue;               // نص أو null
    Series* s = seriesFor(w);
    if (s) { s->sum += x; s->n++; }
  }
  return any;
}
static void commitAll() { for (auto& s : S) if (s.v) commit(s, curSlot, curTimed); }

void history_begin() { if (!mux) mux = xSemaphoreCreateMutex(); sampleAt = slotAt = millis(); }

void history_tick() {
  if (!mux || (int32_t)(millis() - sampleAt) < 0) return;
  sampleAt = millis() + SAMPLE_MS;
  uint32_t now = history_now();
  xSemaphoreTake(mux, portMAX_DELAY);
  // أغلق الفترة السابقة قبل أخذ عينة من الجديدة
  if (now) {
    uint32_t sl = now / HIST_STEP;
    if (!curTimed || sl != curSlot) { if (curTimed) commitAll(); curSlot = sl; curTimed = true; }
  } else if (millis() - slotAt >= HIST_STEP * 1000UL) { curTimed = false; commitAll(); slotAt = millis(); }
  bool any = sampleAll();
  xSemaphoreGive(mux);
  // اطلب الوقت مرة إن لم يطلبه سكريبت (بلا تغيير المنطقة الزمنية)
  if (any && !now && !sntpAsked && millis() > 15000 && WiFi.status() == WL_CONNECTED) {
    sntpAsked = true;
    if (!esp_sntp_enabled()) { esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL); esp_sntp_setservername(0, "pool.ntp.org"); esp_sntp_init(); }
  }
}

void history_flush() {
  if (!mux) return;
  uint32_t now = history_now();
  xSemaphoreTake(mux, portMAX_DELAY);
  if (now) { uint32_t sl = now / HIST_STEP; if (curTimed && sl != curSlot) commitAll(); curSlot = sl; curTimed = true; }
  sampleAll(); commitAll();
  for (auto& s : S) if (s.v) save(s);
  xSemaphoreGive(mux);
}

void history_forget(const char* script) {
  if (!mux) return;
  xSemaphoreTake(mux, portMAX_DELAY);
  for (auto& s : S) if (s.v && !strcmp(s.script, script)) { free(s.v); memset(&s, 0, sizeof s); }
  xSemaphoreGive(mux);
  // وملفاته، ولو لم تُحمَّل منذ الإقلاع. نجمع الأسماء أولًا: الحذف أثناء المرور على المجلد غير مضمون
  String names[MAX_SERIES]; int n = 0; String pre = String(script) + "__";
  File d = LittleFS.open(HIST_DIR, "r");
  if (!d || !d.isDirectory()) return;
  for (File f = d.openNextFile(); f && n < MAX_SERIES; f = d.openNextFile()) {
    String nm = f.name(); int k = nm.lastIndexOf('/'); if (k >= 0) nm = nm.substring(k + 1);
    if (nm.startsWith(pre)) names[n++] = nm;
  }
  d.close();
  for (int i = 0; i < n; i++) LittleFS.remove(String(HIST_DIR) + "/" + names[i]);
}

static uint32_t ageOf(const Series& s) {                          // ثوانٍ منذ منتصف آخر فترة
  uint32_t now = history_now();
  if (s.timed && now) { uint32_t mid = s.slot * HIST_STEP + HIST_STEP / 2; return now > mid ? now - mid : 0; }
  return (millis() - slotAt) / 1000;
}
String history_list_json() {
  JsonDocument d; JsonArray a = d.to<JsonArray>();
  if (mux) {
    xSemaphoreTake(mux, portMAX_DELAY);
    for (auto& s : S) if (s.v) {
      JsonObject o = a.add<JsonObject>();
      o["k"] = s.key; o["script"] = s.script; o["label"] = s.label; o["unit"] = s.unit; o["n"] = s.count;
      o["live"] = millis() - s.seenAt < 3 * SAMPLE_MS;
    }
    xSemaphoreGive(mux);
  }
  String r; serializeJson(d, r); return r;
}
bool history_data_json(const char* key, String& out) {
  if (!mux) return false;
  bool ok = false;
  xSemaphoreTake(mux, portMAX_DELAY);
  for (auto& s : S) if (s.v && !strcmp(s.key, key)) {
    ok = true; out.reserve(64 + s.count * 8);
    char b[64]; snprintf(b, sizeof b, "{\"step\":%d,\"age\":%u,\"timed\":%s,\"v\":[", HIST_STEP, (unsigned)ageOf(s), s.timed ? "true" : "false"); out = b;
    for (int i = 0; i < s.count; i++) {
      float x = at(s, i);
      if (std::isfinite(x)) snprintf(b, sizeof b, "%s%.6g", i ? "," : "", (double)x); else snprintf(b, sizeof b, "%snull", i ? "," : "");
      out += b;
    }
    out += "]}";
  }
  xSemaphoreGive(mux);
  return ok;
}
