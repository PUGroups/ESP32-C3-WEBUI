// اختبار محرك Lua (src/lua_engine.cpp) على الحاسوب بعتاد وهمي (tools/lua/host).
// كل حالة تعمل في عملية منفصلة: انهيار حالة = فشلها وحدها. التشغيل: bash tools/lua/run_tests.sh <ArduinoJson/src>
#include <sys/wait.h>
#include <functional>
#include <fstream>
#include <sstream>
#include <Arduino.h>
#include "lua_engine.h"
#include "drv_loader.h"
#include "fs_router.h"
#include "Wire.h"
#include "SPI.h"
#include <pthread.h>
#include <stdarg.h>
#include <unistd.h>
int pins[32];ESP_ ESP;W_ Wire;S_ SPI;FS_ LittleFS;std::map<std::string,std::string> disk;std::recursive_mutex dm;std::string lg;std::mutex lm;
// وقت حقيقي
uint32_t millis(){static auto t0=std::chrono::steady_clock::now();return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count()+1;}
void delay(uint32_t n){usleep(n*1000);}
void logPrintf(const char*f,...){char b[300];va_list a;va_start(a,f);vsnprintf(b,300,f,a);va_end(a);std::lock_guard<std::mutex>l(lm);lg+=b;}
bool requestDeepSleep(uint32_t,uint32_t,int){return 1;}const char*WR="reset";const char*wakeReason(int*p){*p=-1;return WR;}
static uint8_t*stk;static void(*fn)(void*);static void*tr(void*){fn(0);return 0;}
#define STK 65536
void xTaskCreate(void(*f)(void*),const char*,int,void*,int,void*){fn=f;pthread_attr_t a;pthread_attr_init(&a);posix_memalign((void**)&stk,4096,STK);pthread_attr_setstack(&a,stk,STK);pthread_t t;pthread_create(&t,&a,tr,0);}
uint8_t*xTaskGetStackStart(void*){return stk;}
DrvEntry A,B;DrvEntry*drv_acquire(const char*n){return !strcmp(n,"a")?&A:!strcmp(n,"b")?&B:0;}void drv_release(DrvEntry*){}int drv_snapshot(DrvBrief*,int){return 0;}
int drv_vm_open(DrvEntry*,const drv_kv_t*,int,uint32_t*c){*c=1;return 0;}int drv_vm_invoke(DrvEntry*,int,uint32_t,const drv_val_t*,int,drv_val_t*,int*n){*n=0;return 0;}void drv_vm_close(DrvEntry*,uint32_t){}
bool run(const char*n,const char*c){return luaeng_run(n,c,strlen(c));}
void w(int ms){usleep(ms*1000);}
const char* luaeng_fw_version(){return "t";}

static bool has(const std::string& t){std::lock_guard<std::mutex>l(lm);return lg.find(t)!=std::string::npos;}
static bool until(std::function<bool()>f,int ms=3000){for(int i=0;i<ms;i+=10){if(f())return true;w(10);}return f();}
static std::string list(){return luaeng_list_text().s;}
static bool started(const char*n){return until([=]{return has(std::string("[")+n+"] started");});}
struct Case{const char*name;std::function<void()>pre;std::function<bool()>body;};
static void autorun(const char*wake){disk["/scripts/autorun.txt"]="s\n";disk["/scripts/s.lua"]="log('hi')";disk["/scripts/.boot"]="3";WR=wake;}
int main(int ac,char**av){
 A.ops.nmethods=3;for(int i=0;i<3;i++){static const char*N[]={"x","y","z"};A.ops.methods[i]={N[i],"",0};}
 B.ops.nmethods=1;B.ops.methods[0]={"q","",0};strcpy(A.name,"a");strcpy(B.name,"b");
 auto no=[]{};std::vector<Case> cs={
 {"basic: timer, bus, long concat",no,[]{run("n","local s='a'..'b'..'c'..'d'..'e'..'f'..'g'..'h'..'i'..'j'..'k'..'l'..'m'..'n'..'o'..'p'..'q'..'r'..'s'..'t' log(s) timer.every(20,function() n=(n or 0)+1 if n==3 then log('tick3') end end) bus.subscribe('t',function(v) log('bus',v.a) end)");
   if(!started("n"))return false;luaeng_bus_publish("t","{\"a\":7}");return until([]{return has("tick3")&&has("bus\t7")&&has("abcdefghijklmnopqrst");});}},
 {"endless loop inside pcall is stopped",no,[]{run("l","while true do pcall(function() while true do end end) end");if(!until([]{return has("too slow");}))return false;run("k","log('alive')");return until([]{return has("[k] alive");});}},
 {"endless loop inside coroutine is stopped",no,[]{run("l","while true do coroutine.resume(coroutine.create(function() while true do end end)) end");return until([]{return has("too slow");},6000);}},
 {"strict _G does not crash on stop",no,[]{run("s","setmetatable(_G,{__index=function(t,k) error('undef '..k) end})");if(!started("s"))return false;luaeng_stop("s");return until([]{return has("[s] stopped");});}},
 {"deep C recursion is an error, not a stack overflow",no,[]{run("d","local e local function f() local ok,m=pcall(f) if not ok and not e then e=m end end f() log('err:',tostring(e))");return until([]{return has("C stack overflow");});}},
 {"deep recursion through gsub",no,[]{run("d","local function f() string.gsub('a','a',f) end f()");return until([]{return has("C stack overflow");});}},
 {"emit sends simple tables",no,[]{run("e","local p=ui.panel('x') p:emit('d',{21.5,40}) p:emit('w',{t=1.5}) p:emit('s','ok')");if(!started("e"))return false;auto j=luaeng_ui_poll_json(0).s;return j.find("[21.5,40]")!=std::string::npos&&j.find("{\"t\":1.5}")!=std::string::npos&&j.find("\"ok\"")!=std::string::npos;}},
 {"emit rejects oversized tables",no,[]{run("e","local p=ui.panel('x') p:emit('d',{('x'):rep(30),('y'):rep(30)})");return until([]{return has("emit: table must be simple");});}},
 {"UI events reach the script",no,[]{run("u","local p=ui.panel('x') p:button('b','B',function(v) log('got',v) end)");if(!started("u"))return false;luaeng_ui_event(0,"b","5");return until([]{return has("got\t5");});}},
 {"failed scripts free their slot",no,[]{run("e1","error('x')");run("e2","error('x')");run("e3","error('x')");w(300);run("ok","log('ran')");return until([]{return has("[ok] ran");});}},
 {"shutdown runs on_stop and saves storage",no,[]{run("kv","storage.set('n',5) function on_stop() storage.set('z',1) end");if(!started("kv"))return false;luaeng_shutdown(false);auto&d=disk["/scripts/.data/kv.json"];return d.find("\"n\":5")!=std::string::npos&&d.find("\"z\":1")!=std::string::npos;}},
 {"delete removes storage",no,[]{run("kv","storage.set('n',5)");if(!started("kv"))return false;luaeng_delete("kv");return until([]{return list().find("kv")==std::string::npos;})&&(w(50),!disk.count("/scripts/.data/kv.json"));}},
 {"driver method on another driver's handle",no,[]{run("m","local a=drv.open('a') local b=drv.open('b') log(a.z(b)) log(a:x())");return until([]{return has("nil\tbad_args")&&has("[m] true");});}},
 {"autorun survives deep-sleep wakes",[]{autorun("timer");},[]{return until([]{return has("[s] hi");})&&disk["/scripts/autorun.txt"]=="s\n";}},
 {"autorun disabled after quick reboots",[]{autorun("reset");},[]{return until([]{return has("autorun disabled");})&&disk["/scripts/autorun.txt"].empty();}},
 };
 // كل تطبيقات المتجر: تعمل دون خطأ حتى إن لم يكن الدرايفر مثبّتًا
 for(int i=1;i<ac;i++){std::ifstream f(av[i]);std::stringstream b;b<<f.rdbuf();std::string code=b.str(),*nm=new std::string(av[i]);*nm="app "+nm->substr(nm->rfind('/')+1);
  cs.push_back({nm->c_str(),no,[code]{run("app",code.c_str());return started("app")&&(w(1200),!has("ERROR")&&list().find("running")!=std::string::npos);}});}
 int bad=0;
 for(auto&c:cs){fflush(stdout);pid_t p=fork();
  if(!p){alarm(20);c.pre();luaeng_begin();bool ok=c.body();if(!ok){std::lock_guard<std::mutex>l(lm);fprintf(stderr,"%s\n",lg.substr(0,1500).c_str());}_exit(ok?0:1);}
  int st;waitpid(p,&st,0);bool ok=WIFEXITED(st)&&WEXITSTATUS(st)==0;bad+=!ok;printf("%s  %s%s\n",ok?"OK  ":"FAIL",c.name,WIFSIGNALED(st)?" (crashed)":"");}
 printf("%d/%zu passed\n",(int)cs.size()-bad,cs.size());return bad?1:0;}
