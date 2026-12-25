// عتاد وهمي ودوال مساعدة مشتركة بين اختبارات المحرك وMQTT
#pragma once
#include <Arduino.h>
#include "lua_engine.h"
#include "drv_loader.h"
#include "fs_router.h"
#include "Wire.h"
#include "SPI.h"
#include "mqtt_ha.h"
#include "WiFi.h"
#include <functional>
#include <pthread.h>
#include <stdarg.h>
#include <unistd.h>
WiFi_ WiFi;void mqttTelemetry(JsonDocument&d){d["temp"]=40.5;d["rssi"]=-50;}static volatile bool g_restart=false;void mqttRestartRequested(){g_restart=true;}
int pins[32];ESP_ ESP;W_ Wire;S_ SPI;FS_ LittleFS;std::map<std::string,std::string> disk;std::recursive_mutex dm;std::string lg;std::mutex lm;
// وقت حقيقي
uint32_t millis(){static auto t0=std::chrono::steady_clock::now();return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count()+1;}
void delay(uint32_t n){usleep(n*1000);}
void logPrintf(const char*f,...){char b[300];va_list a;va_start(a,f);vsnprintf(b,300,f,a);va_end(a);std::lock_guard<std::mutex>l(lm);lg+=b;}
bool requestDeepSleep(uint32_t,uint32_t,int){return 1;}const char*WR="reset";const char*wakeReason(int*p){*p=-1;return WR;}
static uint8_t*stk;struct Tk{void(*f)(void*);};static void*tr(void*p){((Tk*)p)->f(0);return 0;}
#define STK 65536
// المكدس المقيس هو مكدس مهمة Lua وحدها
void xTaskCreate(void(*f)(void*),const char*n,int,void*,int,void*){pthread_attr_t a;pthread_attr_init(&a);void*m;posix_memalign(&m,4096,STK);if(!strcmp(n,"lua"))stk=(uint8_t*)m;pthread_attr_setstack(&a,m,STK);pthread_t t;pthread_create(&t,&a,tr,new Tk{f});}
uint8_t*xTaskGetStackStart(void*){return stk;}
// حساسات وهمية تعيد قيمًا ثابتة بوحدات الدرايفرات الحقيقية (g_simFail: فشل القراءة)
struct Sim{const char*name;std::vector<int>v;DrvEntry e;};static bool g_sims=false;static volatile bool g_simFail=false;
static Sim sims[]={{"sht31",{2150,4025}},{"aht20",{2150,4025}},{"bme280",{2150,101325,4025}},{"bh1750",{1234}},{"ina219",{12000,500,6000}},{"mpu6050",{0,1000,1000,0,0,0,0}}};
DrvEntry A,B;DrvEntry*drv_acquire(const char*n){for(auto&s:sims)if(g_sims&&!strcmp(n,s.name)){s.e.ops.nmethods=1;s.e.ops.methods[0]={"read","",0};strcpy(s.e.name,s.name);return &s.e;}return !strcmp(n,"a")?&A:!strcmp(n,"b")?&B:0;}void drv_release(DrvEntry*){}int drv_snapshot(DrvBrief*,int){return 0;}
int drv_vm_open(DrvEntry*,const drv_kv_t*,int,uint32_t*c){*c=1;return 0;}int drv_vm_invoke(DrvEntry*d,int,uint32_t,const drv_val_t*,int,drv_val_t*r,int*n){*n=0;for(auto&s:sims)if(d==&s.e){if(g_simFail)return 5;for(int x:s.v){r[*n].type=DRV_INT;r[(*n)++].v.i=x;}}return 0;}void drv_vm_close(DrvEntry*,uint32_t){}
bool run(const char*n,const char*c){return luaeng_run(n,c,strlen(c));}
void w(int ms){usleep(ms*1000);}
const char* luaeng_fw_version(){return "t";}

static bool has(const std::string& t){std::lock_guard<std::mutex>l(lm);return lg.find(t)!=std::string::npos;}
static bool until(std::function<bool()>f,int ms=3000){for(int i=0;i<ms;i+=10){if(f())return true;w(10);}return f();}
static std::string list(){return luaeng_list_text().s;}
static bool started(const char*n){return until([=]{return has(std::string("[")+n+"] started");});}
