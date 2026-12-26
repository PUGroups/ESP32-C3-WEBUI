#pragma once
#include <LittleFS.h>
#include <map>
#include <fstream>
struct Preferences{std::map<std::string,uint32_t>m;std::string p;bool begin(const char*n,bool=false){p=std::string(getenv("DISK"))+"/nvs_"+n;m.clear();std::ifstream f(p);std::string k;uint32_t v;while(f>>k>>v)m[k]=v;return true;}void end(){}
void sv(){std::ofstream f(p);for(auto&x:m)f<<x.first<<" "<<x.second<<"\n";}void putUInt(const char*k,uint32_t v){m[k]=v;sv();}void putBool(const char*k,bool v){putUInt(k,v);}uint32_t getUInt(const char*k,uint32_t d=0){return m.count(k)?m[k]:d;}bool getBool(const char*k,bool d=false){return getUInt(k,d);}};
