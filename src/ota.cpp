#include "app.h"
#include <Update.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_system.h>

static portMUX_TYPE otaMux = portMUX_INITIALIZER_UNLOCKED;
static bool otaBusy = false;
struct OtaReq {
  bool active = false;
  bool started = false;
  bool finished = false;
  bool sawBytes = false;
  bool fs = false;
  bool fsUnmounted = false;
  bool busyReject = false;
  char err[64] = "";
};

// --- الرجوع التلقائي بعد تحديث فاشل ---
// بعد OTA يبقى البرنامج الجديد "تحت التجربة" حتى يعمل OTA_CONFIRM_MS. إن انهار OTA_MAX_CRASH مرات قبلها نعود إلى القسم السابق.
// يُحسب الانهيار فقط (panic/watchdog) لا قطع الكهرباء ولا إعادة التشغيل العادية. والحد 5 أعلى من حارس التشغيل
// التلقائي (3)، كي يُعطَّل السكريبت المتسبب أولًا بدل اتهام البرنامج. لا يحتاج bootloader جديدًا فيعمل مع الأجهزة الحالية.
#define OTA_CONFIRM_MS 60000UL
#define OTA_MAX_CRASH  5
bool otaTrial = false, otaRolledBack = false;
static void otaArm() {
  otaTrial = false;                                               // لا تؤكّد النسخة الحالية فوق سجل الجديدة
  const esp_partition_t* next = esp_ota_get_boot_partition();     // Update.end جعله قسم الإقلاع
  Preferences p; if (!next || !p.begin("ota", false)) return;
  p.putUInt("trial", next->address); p.putUInt("crash", 0); p.putBool("rolled", false);
  p.end();
}
static void otaConfirm() {
  if (!otaTrial) return;
  otaTrial = false;
  Preferences p; if (p.begin("ota", false)) { p.putUInt("trial", 0); p.end(); }
  logPrintf("Update confirmed\n");
}
void otaBootCheck() {
  Preferences p; if (!p.begin("ota", false)) return;
  otaRolledBack = p.getBool("rolled", false);
  const esp_partition_t* run = esp_ota_get_running_partition();
  uint32_t trial = p.getUInt("trial", 0);
  if (trial && run && run->address == trial) {
    otaTrial = true;
    esp_reset_reason_t r = esp_reset_reason();
    if (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT) {
      uint32_t n = p.getUInt("crash", 0) + 1;
      p.putUInt("crash", n);
      if (n >= OTA_MAX_CRASH) {
        p.putUInt("trial", 0);
        const esp_partition_t* prev = esp_ota_get_next_update_partition(NULL);
        if (prev && esp_ota_set_boot_partition(prev) == ESP_OK) {   // يتحقق من سلامة الصورة قبل اختيارها
          p.putBool("rolled", true); p.end();
          Serial.println("Update keeps crashing, rolling back");
          delay(100); ESP.restart();
        }
        otaTrial = false;
      }
    }
  }
  p.end();
}

void otaTick() {
  static const uint32_t loopT0 = millis();         // من بدء العمل الفعلي: setup قد تستغرق دقيقة في تجربة شبكات الواي فاي
  if (otaTrial && millis() - loopT0 > OTA_CONFIRM_MS) otaConfirm();
}

// OTA: admin يحدّث البرنامج أو الواجهة، ومفتاح الطوارئ يحدّث الواجهة (type=fs) فقط
static bool otaAllowed(AsyncWebServerRequest *request) {
    if (isAdminToken(request)) return true;
    bool fs = request->hasParam("type") && request->getParam("type")->value() == "fs";
    return fs && isAuthorizedEm(request);
}

// POST /api/ota
void setupOtaApi() {
  // --- OTA (admin، أو مفتاح الطوارئ للواجهة فقط): POST /api/ota?type=fw  (firmware.bin)  أو  type=fs  (littlefs.bin) ---
  server.on("/api/ota", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!otaAllowed(request)) { request->send(401); return; }
    OtaReq* ota = (OtaReq*)request->_tempObject;
    if (!ota) { request->send(400, "application/json", "{\"error\":\"no file\"}"); return; }
    if (ota->busyReject) { request->send(409, "application/json", "{\"error\":\"ota busy\"}"); return; }
    const bool isFs = ota->fs;
    bool active = ota->active, started = ota->started, finished = ota->finished, unmounted = ota->fsUnmounted;
    char err[64]; strlcpy(err, ota->err, sizeof(err));
    ota->active = false;
    if (active) {
      if (started) Update.abort();
      if (unmounted && (err[0] || !finished)) LittleFS.beginC();
      portENTER_CRITICAL(&otaMux);
      otaBusy = false;
      portEXIT_CRITICAL(&otaMux);
    }
    if (err[0]) {
      JsonDocument d; d["error"] = err;
      String out; serializeJson(d, out);
      request->send(500, "application/json", out);
      return;
    }
    if (!finished) { request->send(400, "application/json", "{\"error\":\"no file\"}"); return; }
    if (!isFs) otaArm();
    request->send(200, "application/json", "{\"ok\":true}");
    restartPending = true;
  }, [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
    if (!index) {
      if (!otaAllowed(request)) return;
      OtaReq* ota = (OtaReq*)calloc(1, sizeof(OtaReq));
      if (!ota) return;
      request->_tempObject = ota;
      bool alreadyBusy = false;
      portENTER_CRITICAL(&otaMux);
      if (otaBusy) alreadyBusy = true;
      else otaBusy = true;
      portEXIT_CRITICAL(&otaMux);
      if (alreadyBusy) { ota->busyReject = true; strlcpy(ota->err, "ota busy", sizeof(ota->err)); return; }
      ota->active = true;
      request->onDisconnect([ota]() {
        if (!ota->active) return;
        ota->active = false;
        if (ota->started) Update.abort();
        if (ota->fsUnmounted) LittleFS.beginC();
        portENTER_CRITICAL(&otaMux);
        otaBusy = false;
        portEXIT_CRITICAL(&otaMux);
      });
      ota->fs = request->hasParam("type") && request->getParam("type")->value() == "fs";
      if (!ota->fs && len > 0 && data[0] != 0xE9) { strlcpy(ota->err, "not a firmware image", sizeof(ota->err)); return; }
      if (ota->fs) { luaeng_stop_all(); delay(50); LittleFS.endC(); ota->fsUnmounted = true; }
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, ota->fs ? U_SPIFFS : U_FLASH, -1, LOW, ota->fs ? FsRouter::LABEL[0] : nullptr)) {
        strlcpy(ota->err, Update.errorString(), sizeof(ota->err));
        return;
      }
      ota->started = true;
    }
    OtaReq* ota = (OtaReq*)request->_tempObject;
    if (!ota || !ota->active || ota->err[0] || !ota->started) return;
    if (len > 0) {
      if (!ota->sawBytes) {
        ota->sawBytes = true;
        if (!ota->fs && data[0] != 0xE9) {
          strlcpy(ota->err, "not a firmware image", sizeof(ota->err));
          Update.abort();
          ota->started = false;
          return;
        }
      }
      if (Update.write(data, len) != len) {
        strlcpy(ota->err, Update.errorString(), sizeof(ota->err));
        Update.abort();
        ota->started = false;
        return;
      }
    }
    if (final) {
      if (!ota->sawBytes) {
        Update.abort();
        ota->started = false;
        return;
      }
      if (!Update.end(true)) strlcpy(ota->err, Update.errorString(), sizeof(ota->err));
      else ota->finished = true;
      ota->started = false;
    }
  });
}
