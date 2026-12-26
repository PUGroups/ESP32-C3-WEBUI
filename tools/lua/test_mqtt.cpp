// محرك Lua + عميل MQTT الحقيقيان على الحاسوب؛ يتحكم بهما test_mqtt.mjs عبر stdin ويراقبهما من جهة الوسيط
#include "fakes.h"
#include <iostream>
#include <fstream>
#include <sstream>
int main(int,char**av){
  disk["/mqtt.json"]=std::string("{\"en\":true,\"host\":\"broker\",\"port\":")+av[1]+",\"user\":\"u\",\"pass\":\""+av[2]+"\",\"ctl\":"+av[3]+"}";
  mqttc_begin("esp32");luaeng_begin();
  g_sims=true;std::string c;
  while(std::getline(std::cin,c)){
    if(c.rfind("run ",0)==0){auto p=c.find(' ',4);run(c.substr(4,p-4).c_str(),c.substr(p+1).c_str());}
    else if(c.rfind("stop ",0)==0)luaeng_stop(c.substr(5).c_str());
    else if(c.rfind("del ",0)==0)luaeng_delete(c.substr(4).c_str());
    else if(c=="sleep"){mqttc_shutdown(true);printf("SLEPT\n");}
    else if(c=="reboot"){mqttc_shutdown(false);printf("REBOOTED\n");}
    else if(c=="simfail")g_simFail=true;
    else if(c.rfind("file ",0)==0){auto p=c.find(' ',5);std::ifstream f(c.substr(p+1));std::stringstream b;b<<f.rdbuf();run(c.substr(5,p-5).c_str(),b.str().c_str());}
    else if(c=="log"){std::lock_guard<std::mutex>l(lm);printf("LOG %s\nstate=%s restart=%d\nEND\n",lg.c_str(),mqttc_state(),g_restart?1:0);}
    fflush(stdout);
  }
  _exit(0);
}
