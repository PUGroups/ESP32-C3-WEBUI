#pragma once
#include <Arduino.h>
#define UPDATE_SIZE_UNKNOWN 0xFFFFFFFF
#define U_FLASH 0
#define U_SPIFFS 100
struct U_{int t=0;std::string b;bool begin(size_t,int ty=0,int=-1,int=0,const char*l=nullptr){t=ty;b.clear();return true;}size_t write(uint8_t*d,size_t n){b.append((char*)d,n);return n;}bool end(bool=false);void abort(){b.clear();}const char*errorString(){return "x";}};extern U_ Update;
