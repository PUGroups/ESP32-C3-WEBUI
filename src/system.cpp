#include "app.h"
#include "mqtt_ha.h"
#include "history.h"
#include <esp_timer.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <stdarg.h>

FsRouter gFs;
volatile uint32_t restartAt = 0;          // إعادة تشغيل مؤجلة (ms) كي يصل ردّ HTTP أولاً
volatile bool restartPending = false; // إعادة تشغيل مؤجلة (OTA / استعادة النسخة الاحتياطية)

// --- Log ring buffer (يُعرض في تبويب الطرفية) ---
static char logBuf[LOG_SIZE];
static uint32_t logTotal = 0;
static portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;

void logPrintf(const char* fmt, ...) {
  char tmp[160];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
  va_end(ap);
  if (n <= 0) return;
  if (n >= (int)sizeof(tmp)) n = sizeof(tmp) - 1;
  Serial.write((const uint8_t*)tmp, n);
  portENTER_CRITICAL(&logMux);
  for (int i = 0; i < n; i++) logBuf[(logTotal++) % LOG_SIZE] = tmp[i];
  portEXIT_CRITICAL(&logMux);
}

uint32_t logRead(uint32_t since, char* out, uint32_t* totalOut) {
  portENTER_CRITICAL(&logMux);
  uint32_t total = logTotal;
  uint32_t oldest = total > LOG_SIZE ? total - LOG_SIZE : 0;
  uint32_t start = (since > total || since < oldest) ? oldest : since;
  uint32_t n = total - start;
  for (uint32_t i = 0; i < n; i++) out[i] = logBuf[(start + i) % LOG_SIZE];
  portEXIT_CRITICAL(&logMux);
  out[n] = 0; *totalOut = total;
  return n;
}

const char* luaeng_fw_version() { return FW_VERSION; }

uint32_t uptimeSec() { return (uint32_t)(esp_timer_get_time() / 1000000ULL); }

// --- النوم العميق (deep sleep): يُنفَّذ مؤجلًا كي يصل ردّ HTTP وتُسجَّل الرسائل ---
static volatile uint32_t sleepAt = 0;
static uint32_t sleepSecs = 0, sleepMask = 0;
static int sleepLevel = 1;
// secs: مؤقت الاستيقاظ (0 = بلا مؤقت) · mask: بتّات الأرجل 0..5 (RTC) · level: 1 عالٍ / 0 منخفض. يعيد false عند معاملات غير صالحة
bool requestDeepSleep(uint32_t secs, uint32_t mask, int level) {
  if ((mask & ~0x3Fu) || secs > 30UL * 86400UL || (secs == 0 && mask == 0)) return false;
  sleepSecs = secs; sleepMask = mask; sleepLevel = level ? 1 : 0;
  sleepAt = millis() + 800; if (!sleepAt) sleepAt = 1;
  logPrintf("Deep sleep in 0.8s (timer=%us pins=0x%02x level=%d)\n", (unsigned)secs, (unsigned)mask, sleepLevel);
  return true;
}
// سبب الاستيقاظ: "timer" أو "gpio" أو "reset" (إقلاع عادي)، وpin = رقم الرجل أو -1
const char* wakeReason(int* pin) {
  *pin = -1;
  esp_sleep_wakeup_cause_t c = esp_sleep_get_wakeup_cause();
  if (c == ESP_SLEEP_WAKEUP_TIMER) return "timer";
  if (c == ESP_SLEEP_WAKEUP_GPIO || c == ESP_SLEEP_WAKEUP_EXT1) {
    uint64_t m = esp_sleep_get_gpio_wakeup_status();
    for (int i = 0; i < 6; i++) if (m & (1ULL << i)) { *pin = i; break; }
    return "gpio";
  }
  return "reset";
}
static void doDeepSleep() {
  history_flush();
  mqttc_shutdown(true);                             // قبل المحرك: يرسل آخر القيم المعلّقة
  luaeng_shutdown(false);                          // on_stop وحفظ storage قبل فقدان الذاكرة
  WiFi.disconnect(true); WiFi.mode(WIFI_OFF);
  if (sleepSecs) esp_sleep_enable_timer_wakeup((uint64_t)sleepSecs * 1000000ULL);
  if (sleepMask) {
    for (int i = 0; i < 6; i++) if (sleepMask & (1u << i)) {
      gpio_set_direction((gpio_num_t)i, GPIO_MODE_INPUT);
      if (sleepLevel) { gpio_pullup_dis((gpio_num_t)i); gpio_pulldown_en((gpio_num_t)i); }
      else { gpio_pulldown_dis((gpio_num_t)i); gpio_pullup_en((gpio_num_t)i); }
      gpio_hold_en((gpio_num_t)i);                 // يُبقي السحب فعّالًا أثناء النوم
    }
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(sleepMask, sleepLevel ? ESP_GPIO_WAKEUP_GPIO_HIGH : ESP_GPIO_WAKEUP_GPIO_LOW);
  }
  esp_deep_sleep_start();
}

void sleepTick() { if (sleepAt && (int32_t)(millis() - sleepAt) >= 0) { sleepAt = 0; doDeepSleep(); } }

void restartNow() { history_flush(); mqttc_shutdown(false); luaeng_shutdown(true); ESP.restart(); }
