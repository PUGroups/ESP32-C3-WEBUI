#pragma once
// أقسام LittleFS كمجلدات حقيقية تحت $DISK (تبقى بين مرات التشغيل)
#include <Arduino.h>
#include <filesystem>
#include <memory>
#include <vector>
namespace sfs=std::filesystem;
struct File{struct I{std::string p;FILE*f=nullptr;bool d=false;std::vector<std::string> ls;size_t i=0;~I(){if(f)fclose(f);}};std::shared_ptr<I> x;
 operator bool()const{return (bool)x;}bool isDirectory()const{return x&&x->d;}void close(){x.reset();}String name()const{return String(sfs::path(x->p).filename().string());}
 size_t size()const{if(!x||x->d)return 0;fflush(x->f);return sfs::file_size(x->p);}size_t write(const uint8_t*b,size_t n){return x&&x->f?fwrite(b,1,n,x->f):0;}size_t write(uint8_t c){return write(&c,1);}size_t print(const String&s){return write((const uint8_t*)s.c_str(),s.length());}
 size_t read(uint8_t*b,size_t n){return x&&x->f?fread(b,1,n,x->f):0;}int read(){uint8_t c;return read(&c,1)?c:-1;}int peek(){int c=read();if(c>=0)ungetc(c,x->f);return c;}int available(){return x&&x->f?(int)(size()-ftell(x->f)):0;}size_t readBytes(char*b,size_t n){return read((uint8_t*)b,n);}
 String readString(){std::string s;char b[4096];size_t n;while(x&&x->f&&(n=fread(b,1,sizeof b,x->f)))s.append(b,n);return String(s);}
 File openNextFile(){File f;if(!x||x->i>=x->ls.size())return f;return at(x->ls[x->i++],"r");}
 static File at(const std::string&p,const char*m){File f;bool dir=sfs::is_directory(p);if(*m=='r'&&!sfs::exists(p))return f;auto i=std::make_shared<I>();i->p=p;i->d=dir;if(dir){for(auto&e:sfs::directory_iterator(p))i->ls.push_back(e.path().string());}else if(!(i->f=fopen(p.c_str(),*m=='w'?"wb":*m=='a'?"ab":"rb")))return f;f.x=i;return f;}};
namespace fs{using ::File;struct FS{std::string r;std::string P(const String&p)const{return r+(p.startsWith("/")?p.s:"/"+p.s);}
 File open(const String&p,const char*m="r",bool=false){return File::at(P(p),m);}bool exists(const String&p){return sfs::exists(P(p));}
 bool remove(const String&p){return !sfs::is_directory(P(p))&&sfs::remove(P(p));}bool mkdir(const String&p){std::error_code e;return sfs::create_directory(P(p),e);}bool rmdir(const String&p){std::error_code e;return sfs::is_directory(P(p))&&sfs::remove(P(p),e);}
 bool rename(const String&a,const String&b){std::error_code e;if(!exists(a))return false;sfs::rename(P(a),P(b),e);return !e;}};
struct LittleFSFS:FS{bool begin(bool=false,const char*mp="",int=10,const char*l=""){r=std::string(getenv("DISK"))+"/"+l;sfs::create_directories(r);return true;}void end(){}bool format(){sfs::remove_all(r);return sfs::create_directories(r);}size_t totalBytes(){return 524288;}size_t usedBytes(){size_t n=0;for(auto&e:sfs::recursive_directory_iterator(r))if(e.is_regular_file())n+=e.file_size();return n;}};}
