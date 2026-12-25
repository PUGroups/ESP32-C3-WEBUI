#pragma once
// سجل آخر 24 ساعة لكل حساس mqtt.sensor (يعمل حتى لو كان MQTT معطّلًا): متوسط كل 5 دقائق في الذاكرة، ويُحفظ كل ساعة وقبل إعادة التشغيل/النوم
#include <Arduino.h>
#define HIST_STEP   300                 // ثوانٍ لكل نقطة
#define HIST_POINTS 288                 // 24 ساعة
#define HIST_DIR    "/hist"

void history_begin();
void history_tick();                    // من loop()
void history_flush();                   // قبل إعادة التشغيل أو النوم، وقبل إيقاف السكريبتات
void history_forget(const char* script);
String history_list_json();
bool history_data_json(const char* key, String& out);
extern uint32_t (*history_now)();       // ثوانٍ منذ 1970 أو 0 إن لم يُضبط الوقت (قابلة للاستبدال في الاختبارات)
