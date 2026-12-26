#pragma once
// عميل MQTT مع اكتشاف Home Assistant التلقائي (انظر docs/MQTT.md).
// مهمة FreeRTOS مستقلة تبدأ فقط إن كان MQTT مفعّلًا؛ الاتصال البطيء بالوسيط لا يعطّل الواجهة ولا السكريبتات.
#include <Arduino.h>
#include <ArduinoJson.h>

#define MQTT_FILE    "/mqtt.json"     // {"en":bool,"host":..,"port":1883,"user":..,"pass":..,"disc":bool,"ctl":bool}
#define MQTT_TOPIC_LEN 64
#define MQTT_DATA_LEN  128

void mqttc_begin(const char* deviceName);        // يحسب المعرّف ويبدأ المهمة إن كان مفعّلًا
void mqttc_reload();                             // بعد حفظ الإعدادات
void mqttc_shutdown(bool sleeping, uint32_t maxMs = 2000);   // يرسل المعلّق ثم يقطع. عند النوم لا يعلن offline كي تبقى آخر قراءة ظاهرة
void mqttc_forget(const char* script);           // حُذف السكريبت: احذف كياناته من Home Assistant
bool mqttc_connected();
const char* mqttc_state();                       // off | no_wifi | connecting | connected | bad_login | unreachable | error
const char* mqttc_base();                        // esp32c3/<id>
bool mqttc_publish(const char* topic, const char* data, bool retain);   // آمنة من أي مهمة؛ false = الطابور ممتلئ أو MQTT معطّل
bool mqttTopicMatch(const char* pattern, const char* topic);
bool mqttLoad(JsonDocument& d);

// يُنفَّذ في main.cpp
void mqttTelemetry(JsonDocument& d);
void mqttRestartRequested();
