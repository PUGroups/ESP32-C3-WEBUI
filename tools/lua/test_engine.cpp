// اختبار محرك Lua (src/lua_engine.cpp) على الحاسوب بعتاد وهمي (tools/lua/host).
// كل حالة تعمل في عملية منفصلة: انهيار حالة = فشلها وحدها. التشغيل: bash tools/lua/run_tests.sh <ArduinoJson/src>
#include <sys/wait.h>
#include <functional>
#include <fstream>
#include <sstream>
#include "fakes.h"
#include "history.h"
static uint32_t T=1800000000u;static uint32_t fakeNow(){return T;}static uint32_t noTime(){return 0;}
static std::string data(){String o;return history_data_json("h__t",o)?o.s:"none";}
static std::string vals(){auto s=data();auto i=s.find('[');return i==std::string::npos?s:s.substr(i);}
static bool sensor(){run("h","mqtt.sensor('t',{name='T',unit='C'}) mqtt.set('t',20) bus.subscribe('v',function(v) mqtt.set('t',v) end)");return started("h");}
static void setv(const char*v){luaeng_bus_publish("v",v);w(80);}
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
 {"mqtt API is safe while MQTT is off",no,[]{run("q","log(mqtt.connected(),mqtt.publish('a/b',1)) mqtt.sensor('t',{unit='C'}) mqtt.set('t',2.5) mqtt.subscribe('~/x',function() end) mqtt.unsubscribe('~/x') log(pcall(mqtt.publish,'a/#',1)) log(pcall(mqtt.set,'zz',1))");return until([]{return has("[q] false\tfalse")&&has("wildcard not allowed")&&has("mqtt.sensor('zz')")&&has("[q] started");});}},
 {"mqtt topic matching",no,[]{auto m=mqttTopicMatch;return m("a/b","a/b")&&!m("a/b","a/c")&&!m("a/b","a/bc")&&!m("a/bc","a/b")&&m("a/+/c","a/x/c")&&!m("a/+","a/x/y")&&m("a/#","a/x/y")&&m("a/#","a")&&m("#","z/y")&&!m("a/b/c","a/b")&&m("+/+","a/b")&&!m("+","a/b");}},
 {"history: averages, gaps, reload, delete",[]{history_now=fakeNow;},[]{
   if(!sensor())return false;history_begin();history_flush();if(vals()!="[20]}")return false;
   T+=300;setv("30");history_flush();if(vals()!="[20,30]}")return false;
   T+=900;setv("40");history_flush();if(vals()!="[20,30,null,null,40]}")return false;       // فترتان فائتتان
   setv("50");history_flush();if(vals()!="[20,30,null,null,50]}")return false;               // الفترة نفسها تُحدَّث
   setv("null");T+=300;history_flush();if(vals()!="[20,30,null,null,50]}")return false;      // قراءة فاشلة لا تُسجَّل
   if(history_list_json().s.find("\"unit\":\"C\"")==std::string::npos||!disk.count("/hist/h__t.bin"))return false;
   auto keep=disk["/hist/h__t.bin"];luaeng_delete("h");if(!until([]{return !luaeng_item(40,new LuaItem);})||(w(60),vals()!="none"))return false;
   disk["/hist/h__t.bin"]=keep;T+=100*86400;lg.clear();if(!sensor())return false;history_flush();   // بعد غياب طويل: آخر 24 ساعة فقط
   auto s=vals();return std::count(s.begin(),s.end(),',')==287&&s.substr(s.size()-5)==",20]}";}},
 {"history: corrupt file and no clock",[]{history_now=noTime;disk["/hist/h__t.bin"]="garbage";},[]{
   if(!sensor())return false;history_begin();history_flush();setv("21.5");history_flush();return vals()=="[20,21.5]}";}},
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
