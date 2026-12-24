#pragma once
#include <Arduino.h>
struct IPAddress{uint8_t b[4]={127,0,0,1};IPAddress(){}IPAddress(uint8_t a,uint8_t c,uint8_t d,uint8_t e){b[0]=a;b[1]=c;b[2]=d;b[3]=e;}String toString()const{char t[20];snprintf(t,20,"%u.%u.%u.%u",b[0],b[1],b[2],b[3]);return String(t);}};
