#pragma once
#include <Arduino.h>
#include <map>
#include <memory>
extern std::map<std::string,std::string> disk;extern std::recursive_mutex dm;
struct File{std::string p;bool ok=0,w=0;std::string name_;operator bool()const{return ok;}bool isDirectory(){return 0;}size_t size(){return disk[p].size();}
size_t read(uint8_t*b,size_t n){auto&s=disk[p];n=std::min(n,s.size());memcpy(b,s.data(),n);return n;}String readString(){return String(disk[p]);}
size_t write(const uint8_t*b,size_t n){disk[p].append((const char*)b,n);return n;}size_t print(const String&s){disk[p]+=s.s;return s.length();}void close(){}String name(){return String(name_);}File openNextFile(){return File();}};
struct FS_{File open(const String&p,const char*m="r"){File f;f.p=p.s;if(*m=='w'){disk[p.s]="";f.ok=1;}else f.ok=disk.count(p.s);return f;}
bool exists(const String&p){return disk.count(p.s);}bool remove(const String&p){return disk.erase(p.s);}bool mkdir(const String&){return 1;}bool rename(const String&a,const String&b){if(!disk.count(a.s))return 0;disk[b.s]=disk[a.s];disk.erase(a.s);return 1;}};extern FS_ LittleFS;
