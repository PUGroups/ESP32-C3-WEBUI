#pragma once
#define MSBFIRST 1
struct SPISettings{SPISettings(uint32_t,int,int){}};struct S_{void begin(int,int,int,int){}void end(){}void beginTransaction(SPISettings){}void endTransaction(){}void writeBytes(const uint8_t*,uint32_t){}void transferBytes(const uint8_t*,uint8_t*,uint32_t){}};extern S_ SPI;
