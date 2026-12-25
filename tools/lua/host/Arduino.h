#pragma once
#include <string>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <type_traits>
class String{public:std::string s;String(){}String(const char*c):s(c?c:""){}String(const std::string&x):s(x){}
explicit String(unsigned v,int b2):s(){char b[20];snprintf(b,20,b2==16?"%x":"%u",v);s=b;}explicit String(long v):s(std::to_string(v)){}explicit String(unsigned long v):s(std::to_string(v)){}explicit String(double v,int d=2){char b[40];snprintf(b,40,"%.*f",d,v);s=b;}explicit String(char c):s(1,c){}explicit String(int v):s(std::to_string(v)){}explicit String(unsigned v):s(std::to_string(v)){}
size_t length()const{return s.size();}const char*c_str()const{return s.c_str();}bool reserve(size_t n){s.reserve(n);return 1;}
String&operator+=(const String&o){s+=o.s;return*this;}String&operator+=(const char*o){s+=o;return*this;}String&operator+=(char o){s+=o;return*this;}
bool concat(const char*p,size_t n){s.append(p,n);return 1;}bool concat(const char*p){s+=p;return 1;}
void remove(size_t i,size_t n=std::string::npos){if(i<s.size())s.erase(i,n);}bool isEmpty()const{return s.empty();}void toLowerCase(){for(auto&c:s)c=tolower(c);}void toUpperCase(){for(auto&c:s)c=toupper(c);}int indexOf(const char*c,int f=0)const{auto p=s.find(c,f);return p==std::string::npos?-1:(int)p;}int indexOf(const String&c,int f=0)const{return indexOf(c.c_str(),f);}bool equalsIgnoreCase(const String&o)const{return !strcasecmp(s.c_str(),o.s.c_str());}void replace(const String&a,const String&b){size_t p=0;while(a.s.size()&&(p=s.find(a.s,p))!=std::string::npos){s.replace(p,a.s.size(),b.s);p+=b.s.size();}}bool operator!=(const String&o)const{return s!=o.s;}bool operator==(const String&o)const{return s==o.s;}bool operator==(const char*o)const{return s==o;}bool operator!=(const char*o)const{return s!=o;}
bool startsWith(const String&o)const{return s.rfind(o.s,0)==0;}bool endsWith(const String&o)const{return s.size()>=o.s.size()&&s.compare(s.size()-o.s.size(),std::string::npos,o.s)==0;}
int indexOf(char c,int f=0)const{auto p=s.find(c,f);return p==std::string::npos?-1:(int)p;}
char&operator[](size_t i){return s[i];}int lastIndexOf(char c)const{auto p=s.rfind(c);return p==std::string::npos?-1:(int)p;}String substring(size_t a)const{return String(s.substr(a));}String substring(size_t a,size_t b)const{return String(s.substr(a,b-a));}
char operator[](size_t i)const{return s[i];}long toInt()const{return atol(s.c_str());}
void trim(){size_t a=s.find_first_not_of(" \r\n\t");if(a==std::string::npos){s="";return;}s=s.substr(a,s.find_last_not_of(" \r\n\t")-a+1);}};
template<class T,class=typename std::enable_if<std::is_arithmetic<T>::value>::type>inline String operator+(String a,T b){a.s+=std::is_same<T,char>::value?std::string(1,(char)b):std::to_string(b);return a;}
inline String operator+(String a,const String&b){a.s+=b.s;return a;}inline String operator+(String a,const char*b){a.s+=b;return a;}
uint32_t millis();void delay(uint32_t);inline void delayMicroseconds(uint32_t){}
enum{INPUT,OUTPUT,INPUT_PULLUP,INPUT_PULLDOWN,LOW=0,HIGH=1};extern int pins[32];
inline void pinMode(int,int){}inline void digitalWrite(int p,int v){pins[p]=v;}inline int digitalRead(int p){return pins[p];}
inline int analogRead(int){return 1;}inline int analogReadMilliVolts(int){return 1650;}
typedef int adc_attenuation_t;enum{ADC_0db,ADC_2_5db,ADC_6db,ADC_11db};inline void analogSetPinAttenuation(int,int){}
inline bool ledcAttach(int,int,int){return 1;}inline void ledcDetach(int){}inline void ledcWrite(int,uint32_t){}inline void ledcChangeFrequency(int,int,int){}
inline float temperatureRead(){return 40;}inline void configTzTime(const char*,const char*,const char*){}
struct Serial_{void begin(int){}void setTxTimeoutMs(int){}size_t write(const uint8_t*b,size_t n){return fwrite(b,1,n,stderr);}size_t write(const char*b,size_t n){return fwrite(b,1,n,stderr);}size_t write(const char*b){return write(b,strlen(b));}void println(const char*b){fprintf(stderr,"%s\n",b);}void print(const char*b){fputs(b,stderr);}template<class...A>void printf(const char*f,A...a){fprintf(stderr,f,a...);}};extern Serial_ Serial;
struct ESP_{const char*getChipModel(){return "ESP32-C3";}int getChipRevision(){return 4;}const char*getSdkVersion(){return "host";}uint32_t getFreeHeap(){return 100000;}uint32_t getHeapSize(){return 300000;}uint32_t getMinFreeHeap(){return 90000;}uint32_t getMaxAllocHeap(){return 80000;}[[noreturn]] void restart();uint64_t getEfuseMac(){return 0xA1B2C3000000ull;}};
#define PROGMEM
#define PGM_P const char*
#define pgm_read_byte_near(p) (*(const uint8_t*)(p))
#define strnlen_P strnlen
typedef bool boolean;typedef uint8_t byte;inline void yield(){}
class __FlashStringHelper;extern ESP_ ESP;
#include "freertos/FreeRTOS.h"
