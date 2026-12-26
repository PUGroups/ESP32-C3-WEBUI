#pragma once
#include <Arduino.h>
#include <LittleFS.h>
typedef int esp_err_t;
#define ESP_OK 0
struct esp_partition_t{uint32_t address;};
const esp_partition_t*esp_ota_get_boot_partition();const esp_partition_t*esp_ota_get_running_partition();const esp_partition_t*esp_ota_get_next_update_partition(const esp_partition_t*);int esp_ota_set_boot_partition(const esp_partition_t*);
enum esp_reset_reason_t{ESP_RST_UNKNOWN,ESP_RST_POWERON,ESP_RST_SW,ESP_RST_PANIC,ESP_RST_INT_WDT,ESP_RST_TASK_WDT,ESP_RST_WDT};esp_reset_reason_t esp_reset_reason();
int64_t esp_timer_get_time();uint32_t esp_random();
enum esp_sleep_wakeup_cause_t{ESP_SLEEP_WAKEUP_UNDEFINED,ESP_SLEEP_WAKEUP_TIMER,ESP_SLEEP_WAKEUP_GPIO,ESP_SLEEP_WAKEUP_EXT1};esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause();
inline uint64_t esp_sleep_get_gpio_wakeup_status(){return 0;}inline void esp_sleep_enable_timer_wakeup(uint64_t){}enum{ESP_GPIO_WAKEUP_GPIO_HIGH,ESP_GPIO_WAKEUP_GPIO_LOW};inline void esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(uint64_t,int){}void esp_deep_sleep_start();
typedef int gpio_num_t;enum{GPIO_MODE_INPUT};inline void gpio_set_direction(int,int){}inline void gpio_pullup_dis(int){}inline void gpio_pullup_en(int){}inline void gpio_pulldown_dis(int){}inline void gpio_pulldown_en(int){}inline void gpio_hold_en(int){}inline void gpio_hold_dis(int){}inline void gpio_deep_sleep_hold_en(){}inline void gpio_deep_sleep_hold_dis(){}inline int gpio_get_level(int p){return pins[p];}
