#pragma once
struct W_{bool begin(int,int,uint32_t){return 1;}void end(){}void setClock(uint32_t){}void setTimeOut(int){}void beginTransmission(uint8_t){}int endTransmission(bool=true){return 0;}size_t write(const uint8_t*,size_t n){return n;}size_t write(uint8_t){return 1;}size_t requestFrom(uint16_t,size_t n,bool){return n;}int available(){return 1;}int read(){return 0x58;}};extern W_ Wire;
