#pragma once
#define ESP_SNTP_OPMODE_POLL 0
inline bool esp_sntp_enabled(){return true;}inline void esp_sntp_setoperatingmode(int){}inline void esp_sntp_setservername(int,const char*){}inline void esp_sntp_init(){}
