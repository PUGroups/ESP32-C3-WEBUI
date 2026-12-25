#pragma once
#include <mutex>
#include <condition_variable>
#include <deque>
#include <vector>
#include <thread>
#include <chrono>
#include <cstdint>
#include <cstring>
typedef std::recursive_mutex*SemaphoreHandle_t;typedef std::recursive_mutex portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(m) (m)->lock()
#define portEXIT_CRITICAL(m) (m)->unlock()
#define portMAX_DELAY 0xffffffff
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
inline SemaphoreHandle_t xSemaphoreCreateMutex(){return new std::recursive_mutex;}
inline void xSemaphoreTake(SemaphoreHandle_t m,uint32_t){m->lock();}inline void xSemaphoreGive(SemaphoreHandle_t m){m->unlock();}
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(){return new std::recursive_mutex;}
#define xSemaphoreTakeRecursive xSemaphoreTake
#define xSemaphoreGiveRecursive xSemaphoreGive
struct Q{std::mutex m;std::deque<std::vector<char>>d;size_t n,sz;};typedef Q*QueueHandle_t;
inline Q*xQueueCreate(size_t n,size_t s){Q*q=new Q;q->n=n;q->sz=s;return q;}
inline int xQueueSend(Q*q,const void*p,uint32_t){std::lock_guard<std::mutex>l(q->m);if(q->d.size()>=q->n)return 0;q->d.emplace_back((const char*)p,(const char*)p+q->sz);return 1;}
inline int xQueueReceive(Q*q,void*p,uint32_t t){for(uint32_t i=0;;i++){{std::lock_guard<std::mutex>l(q->m);if(q->d.size()){memcpy(p,q->d.front().data(),q->sz);q->d.pop_front();return 1;}}if(i>=t)return 0;std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
inline void vTaskDelay(uint32_t t){std::this_thread::sleep_for(std::chrono::milliseconds(t>1000?1000:t/50));}
void xTaskCreate(void(*f)(void*),const char*,int,void*,int,void*);
uint8_t*xTaskGetStackStart(void*);
