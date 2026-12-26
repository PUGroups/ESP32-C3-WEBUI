// يشغّل src/main.cpp الحقيقي على الحاسوب: خادم HTTP فعلي، والأقراص في $DISK. يتحكم به test_fw.mjs
// أوامر stdin: pin <n> <0|1> · رمز الخروج: 42 إعادة تشغيل · 43 نوم عميق
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <Wire.h>
#include <SPI.h>
#include <esp_all.h>
#include <pthread.h>
#include <random>
#include <iostream>
int pins[32];WiFi_ WiFi;M_ MDNS;U_ Update;W_ Wire;S_ SPI;ESP_ ESP;Serial_ Serial;
static std::string dk(const char*n){return std::string(getenv("DISK"))+"/"+n;}
static int slotRead(const char*n,int d){int v=d;std::ifstream f(dk(n));f>>v;return v;}static void slotWrite(const char*n,int v){std::ofstream(dk(n))<<v;}
uint32_t millis(){static auto t0=std::chrono::steady_clock::now();return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count()+1;}
void delay(uint32_t n){std::this_thread::sleep_for(std::chrono::milliseconds(n));}int64_t esp_timer_get_time(){return (int64_t)millis()*1000;}
uint32_t esp_random(){static std::random_device r;return r();}
void ESP_::restart(){fprintf(stderr,"<RESTART>\n");_exit(42);}void esp_deep_sleep_start(){fprintf(stderr,"<SLEEP>\n");_exit(43);}
static const char*env(const char*n){auto*e=getenv(n);return e?e:"";}
esp_reset_reason_t esp_reset_reason(){return !strcmp(env("RESET"),"panic")?ESP_RST_PANIC:ESP_RST_SW;}
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause(){return !strcmp(env("RESET"),"timer")?ESP_SLEEP_WAKEUP_TIMER:ESP_SLEEP_WAKEUP_UNDEFINED;}
static esp_partition_t P[2]={{0x10000},{0x1b0000}};static int run(){static int r=slotRead("slot",0);return r;}
const esp_partition_t*esp_ota_get_running_partition(){return &P[run()];}const esp_partition_t*esp_ota_get_boot_partition(){return &P[slotRead("slot",0)];}const esp_partition_t*esp_ota_get_next_update_partition(const esp_partition_t*){return &P[1-run()];}
int esp_ota_set_boot_partition(const esp_partition_t*p){slotWrite("slot",p==&P[1]);return 0;}
bool U_::end(bool){std::ofstream(dk(t==U_FLASH?"fw.bin":"fs.bin"),std::ios::binary)<<b;if(t==U_FLASH)slotWrite("slot",1-run());return true;}
static uint8_t*stk;struct Tk{void(*f)(void*);};static void*tr(void*p){((Tk*)p)->f(0);return 0;}
#define STK 131072
void xTaskCreate(void(*f)(void*),const char*n,int,void*,int,void*){pthread_attr_t a;pthread_attr_init(&a);void*m;posix_memalign(&m,4096,STK);if(!strcmp(n,"lua"))stk=(uint8_t*)m;pthread_attr_setstack(&a,m,STK);pthread_t t;pthread_create(&t,&a,tr,new Tk{f});}
uint8_t*xTaskGetStackStart(void*){return stk;}
void setup();void loop();
int main(){for(auto&p:pins)p=1;run();std::thread([]{std::string c;int p,v;while(std::cin>>c>>p>>v)if(c=="pin")pins[p]=v;_exit(0);}).detach();setup();for(;;)loop();}
