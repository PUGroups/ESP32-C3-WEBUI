#pragma once
// ما يتشاركه البرنامج بين ملفاته. كل ملف مسؤول عن شيء واحد:
//   main.cpp         الإقلاع والحلقة الرئيسية         system.cpp        السجل والنوم وأعلام التأجيل
//   config.cpp       ملفات الإعدادات (كتابة ذرّية)     auth.cpp          كلمات المرور والجلسات وزر إعادة الضبط
//   net.cpp          الواي فاي وmDNS                    ota.cpp           التحديث والرجوع التلقائي
//   terminal.cpp     أوامر الطرفية                     web_util.cpp      أدوات مشتركة للمسارات
//   web_auth.cpp     الدخول                            web_settings.cpp  الإعدادات والنسخ الاحتياطي
//   web_scripts.cpp  السكريبتات والدرايفرات واللوحات   web_em.cpp        صفحة الطوارئ والملفات
#include <Arduino.h>
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include "fs_router.h"
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>
#include "lua_engine.h"

// --- Firmware version (يمكن تمريره من البناء: -DFW_VERSION=\"v1.0.0\") ---
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

// ---------- system.cpp ----------
extern volatile uint32_t restartAt;       // إعادة تشغيل مؤجلة (ms)
extern volatile bool restartPending;
uint32_t uptimeSec();
void sleepTick();
void restartNow();                        // يحفظ السجل والسكريبتات ثم يعيد التشغيل
#define LOG_SIZE 4096
uint32_t logRead(uint32_t since, char* out, uint32_t* total);   // out بحجم LOG_SIZE + 1؛ يعيد عدد البايتات

// ---------- config.cpp ----------
#define MAX_VALUE_LEN  96
#define NETS_FILE "/wifi_nets.json"
#define MAX_NETS 6
extern SemaphoreHandle_t cfgMux;
struct CfgLock {
  CfgLock()  { if (cfgMux) xSemaphoreTakeRecursive(cfgMux, portMAX_DELAY); }
  ~CfgLock() { if (cfgMux) xSemaphoreGiveRecursive(cfgMux); }
};
extern char pinreset[33];
bool updateOrCreateJson(const char* filePath, const char* path, const char* newValue);
bool getJson(const char* filePath, const char* path, char* outValue, size_t outValueSize);
bool writeFileAtomic(const char* path, const char* d, size_t n);
bool writeJsonAtomic(const char* path, JsonVariantConst v);
void loadNets(JsonDocument& d);
void seedDefaultFiles();
void loadsetting();
bool mqttClean(JsonObjectConst in, JsonDocument& out);

// ---------- auth.cpp ----------
#define DEF_ADMIN "admin123"
#define DEF_USER  "user123"
#define DEF_EM    "1234"

enum { ROLE_ADMIN = 1, ROLE_USER = 2 };
extern portMUX_TYPE authMux;              // يحمي الجلسات وaccess_key وemSess
extern char access_key[97], emSess[33];
bool parseLongStrict(const String& s, long& out);
bool hashPassword(const char* plain, char* out, size_t outSz);
bool verifyPassword(const char* plain, const char* stored);
char* generateToken(char* buffer, size_t bufferSize);   // 32 حرفًا + صفر
bool sessionOk(AsyncWebServerRequest* request, uint8_t roles, bool drop = false);
void sessionAdd(const char* tok, uint8_t role);
void sessionDropRoles(uint8_t roles);
bool isAdminToken(AsyncWebServerRequest* request);
bool isAnyToken(AsyncWebServerRequest* request);
bool isAuthorized(AsyncWebServerRequest* request);
bool isAuthorizedEm(AsyncWebServerRequest* request);
void refreshSessionEm(AsyncWebServerResponse* response);
bool validResetPin(long p);
void loadEmKey();                         // /em_key إن وُجد وكان صالحًا
void resetTick();                         // مراقبة زر إعادة ضبط كلمة المرور

// ---------- net.cpp ----------
extern volatile bool wifiIsWorking, wifiApplyPending, mdnsApplyPending;
extern char hostname_[33];
bool validHost(String h);
void applyWiFi();
void netTick();

// ---------- ota.cpp ----------
extern bool otaRolledBack, otaTrial;
void otaBootCheck();
void otaTick();

// ---------- terminal.cpp / web_*.cpp ----------
extern AsyncWebServer server;
bool validPath(const String& p);
bool getPathParam(AsyncWebServerRequest* request, const char* name, String& out);
bool collectBody(AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total, size_t maxBytes);
bool deleteRecursive(String path);
void EmSetupAPI();
void setupFallback();
void setupAuthApi();
void setupSettingsApi();
void setupOtaApi();
void setupBackupApi();
void setupTerminalApi();
void setupScriptsApi();
