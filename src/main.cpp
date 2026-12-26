#include "app.h"
#include "drv_loader.h"
#include "mqtt_ha.h"
#include "history.h"
#include <driver/gpio.h>

// المكتبة تطابق المسار مع كل ما تحته وأول معالج مسجَّل يفوز: سجّل /a/b قبل /a (يتحقق منه tools/lua/test_fw.mjs)
static void setupServerWeb() {
  // التزام سياسة نفس المصدر (same-origin) بدلاً من السماح لأي نطاق خارجي بالوصول للواجهات المحمية
  server.serveStatic("/", LittleFS.c, "/app").setDefaultFile("index.html");
  setupAuthApi();
  setupSettingsApi();
  setupOtaApi();
  setupBackupApi();
  setupTerminalApi();
  setupScriptsApi();
  setupFallback();
}

void setup() {
  Serial.begin(115200);
  otaBootCheck();                                  // أولًا: قبل أي كود قد ينهار
  if (!cfgMux) cfgMux = xSemaphoreCreateRecursiveMutex();
  gpio_deep_sleep_hold_dis();                      // فكّ تثبيت الأرجل بعد الاستيقاظ من النوم العميق
  for (int i = 0; i < 6; i++) gpio_hold_dis((gpio_num_t)i);
  generateToken(emSess, sizeof(emSess));
  if (LittleFS.begin(true)) loadEmKey();           // مفتاح الطوارئ المخصص (اختياري)
  loadsetting();
  EmSetupAPI();
  setupServerWeb();
  drv_boot_load();
  mqttc_begin(hostname_);
  luaeng_begin();
  history_begin();
  server.begin();
}

void loop() {
  otaTick();
  sleepTick();
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) { restartAt = 0; restartNow(); }
  netTick();
  history_tick();
  resetTick();
  if (restartPending) {
    delay(1000); // أمهل الرد وقتاً ليصل ثم أعد التشغيل
    restartNow();
  }
  delay(10);
}
