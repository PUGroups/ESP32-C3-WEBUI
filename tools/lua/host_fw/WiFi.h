#pragma once
// الهواء: الملف $DISK/air فيه شبكة في كل سطر؛ الاتصال ينجح إن كانت الشبكة فيه
#include "Client.h"
#include <fstream>
#include <vector>
#define WiFi_ WiFiBase_
#define WiFi WiFiBase
#include "../host/WiFi.h"
#undef WiFi_
#undef WiFi
enum wifi_mode_t{WIFI_OFF,WIFI_STA,WIFI_AP,WIFI_AP_STA};
#define WIFI_AP WIFI_AP
#define WL_DISCONNECTED 6
#define WIFI_AUTH_OPEN 0
#define WIFI_SCAN_FAILED (-2)
#define WIFI_SCAN_RUNNING (-1)
struct WiFi_{wifi_mode_t m=WIFI_OFF;std::string cur,ap;std::vector<std::string> sc;int scn=-2;
 static std::vector<std::string> air(){std::vector<std::string>v;std::ifstream f(std::string(getenv("DISK"))+"/air");std::string l;while(std::getline(f,l))v.push_back(l);return v;}
 int status(){return cur.size()?WL_CONNECTED:WL_DISCONNECTED;}IPAddress localIP(){return IPAddress(192,168,1,50);}IPAddress softAPIP(){return IPAddress(192,168,4,1);}int RSSI(){return -50;}int RSSI(int){return -50;}
 String SSID(){return String(cur);}String SSID(int i){return String(sc[i]);}int encryptionType(int){return 3;}wifi_mode_t getMode(){return m;}bool mode(wifi_mode_t x){m=x;return true;}bool disconnect(bool=false){cur="";return true;}bool softAPdisconnect(bool=false){ap="";return true;}bool softAP(const char*s,const char*){ap=s;return true;}int softAPgetStationNum(){return 0;}void setHostname(const char*){}
 void begin(const char*s,const char*){for(auto&x:air())if(x==s)cur=s;}int scanNetworks(bool async=false,bool=false){sc=air();scn=sc.size();return async?-1:scn;}int scanComplete(){return scn;}void scanDelete(){scn=-2;}};extern WiFi_ WiFi;
