#pragma once
// خادم HTTP حقيقي على الحاسوب بواجهة ESPAsyncWebServer 3.6.0 التي يستعملها main.cpp.
// المهم: مطابقة المسارات كالمكتبة تمامًا: أول معالج مسجَّل يطابق المسار نفسه أو أي مسار تحته (uri + "/")
#include <Arduino.h>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <LittleFS.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>
enum WebRequestMethod{HTTP_GET=1,HTTP_POST=2,HTTP_DELETE=4,HTTP_PUT=8,HTTP_OPTIONS=64};typedef int WebRequestMethodComposite;
struct NV{String n,v;bool post=false;const String&name()const{return n;}const String&value()const{return v;}};typedef NV AsyncWebHeader;typedef NV AsyncWebParameter;
struct AsyncWebServerResponse{int code=200;std::string type,body;std::vector<std::pair<std::string,std::string>>h;bool addHeader(const char*k,const char*v,bool=true){h.push_back({k,v});return true;}bool addHeader(const char*k,const String&v,bool=true){return addHeader(k,v.c_str());}};
struct AsyncWebServerRequest{
  int m=0;String u;std::vector<NV> hs,ps;std::unique_ptr<AsyncWebServerResponse> out;std::function<void()> dis;void*_tempObject=nullptr;File _tempFile;String empty;
  ~AsyncWebServerRequest(){if(dis)dis();free(_tempObject);}
  int method()const{return m;}const String&url()const{return u;}
  const NV*getHeader(const char*n)const{for(auto&x:hs)if(!strcasecmp(x.n.c_str(),n))return &x;return nullptr;}bool hasHeader(const char*n)const{return getHeader(n);}const String&header(const char*n)const{auto*h=getHeader(n);return h?h->v:empty;}
  const NV*getParam(const char*n,bool post=false,bool=false)const{for(auto&x:ps)if(x.post==post&&x.n==n)return &x;return nullptr;}bool hasParam(const char*n,bool post=false,bool f=false)const{return getParam(n,post,f);}
  void onDisconnect(std::function<void()>f){dis=f;}
  AsyncWebServerResponse*beginResponse(int c,const char*t="",const char*b=""){auto*r=new AsyncWebServerResponse;r->code=c;r->type=t;r->body=b;return r;}
  AsyncWebServerResponse*beginResponse(int c,const char*t,const String&b){return beginResponse(c,t,b.c_str());}
  AsyncWebServerResponse*beginResponse(int c,const char*t,const uint8_t*d,size_t n){auto*r=beginResponse(c,t);r->body.assign((const char*)d,n);return r;}
  AsyncWebServerResponse*beginResponse_P(int c,const char*t,const uint8_t*d,size_t n){return beginResponse(c,t,d,n);}
  AsyncWebServerResponse*beginResponse(fs::FS&f,const String&p,const char*t){File x=f.open(p);auto*r=beginResponse(x?200:404,t);r->body=x.readString().s;return r;}
  void send(AsyncWebServerResponse*r){if(out){fprintf(stderr,"BUG: double send on %s\n",u.c_str());delete r;return;}out.reset(r);}
  void send(int c,const char*t="",const char*b=""){send(beginResponse(c,t,b));}void send(int c,const char*t,const String&b){send(beginResponse(c,t,b));}
};
typedef std::function<void(AsyncWebServerRequest*)> ArRequestHandlerFunction;
typedef std::function<void(AsyncWebServerRequest*,const String&,size_t,uint8_t*,size_t,bool)> ArUploadHandlerFunction;
typedef std::function<void(AsyncWebServerRequest*,uint8_t*,size_t,size_t,size_t)> ArBodyHandlerFunction;
struct AsyncStaticWebHandler{std::string def="index.html";AsyncStaticWebHandler&setDefaultFile(const char*d){def=d;return *this;}AsyncStaticWebHandler&setCacheControl(const char*){return *this;}};
struct AsyncWebServer{
  struct R{std::string uri;int m;ArRequestHandlerFunction a;ArUploadHandlerFunction b;ArBodyHandlerFunction c;};
  int port;std::vector<R> rs;fs::FS*sfs=nullptr;std::string sdir;AsyncStaticWebHandler st;ArRequestHandlerFunction nf;
  AsyncWebServer(int p):port(p){}
  void on(const char*u,int m,ArRequestHandlerFunction a,ArUploadHandlerFunction b=nullptr,ArBodyHandlerFunction c=nullptr){rs.push_back({u,m,a,b,c});}
  AsyncStaticWebHandler&serveStatic(const char*,fs::FS&f,const char*d){sfs=&f;sdir=d;return st;}
  void onNotFound(ArRequestHandlerFunction f){nf=f;}
  static std::string dec(const std::string&s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='+')o+=' ';else if(s[i]=='%'&&i+2<s.size()){o+=(char)strtol(s.substr(i+1,2).c_str(),0,16);i+=2;}else o+=s[i];}return o;}
  static void params(AsyncWebServerRequest&r,const std::string&q,bool post){size_t i=0;while(i<q.size()){size_t e=q.find('&',i);if(e==std::string::npos)e=q.size();auto kv=q.substr(i,e-i);auto k=kv.find('=');NV n;n.n=dec(kv.substr(0,k));n.v=k==std::string::npos?"":dec(kv.substr(k+1));n.post=post;r.ps.push_back(n);i=e+1;}}
  void one(int fd){
    std::string b;char t[4096];size_t he;while((he=b.find("\r\n\r\n"))==std::string::npos){ssize_t n=recv(fd,t,sizeof t,0);if(n<=0)return;b.append(t,n);}
    std::string head=b.substr(0,he),body=b.substr(he+4);AsyncWebServerRequest rq;size_t l=head.find("\r\n");std::string first=head.substr(0,l);auto s1=first.find(' '),s2=first.find(' ',s1+1);
    std::string me=first.substr(0,s1),url=first.substr(s1+1,s2-s1-1);rq.m=me=="GET"?HTTP_GET:me=="POST"?HTTP_POST:me=="DELETE"?HTTP_DELETE:me=="PUT"?HTTP_PUT:HTTP_OPTIONS;
    auto q=url.find('?');if(q!=std::string::npos){params(rq,url.substr(q+1),false);url=url.substr(0,q);}rq.u=dec(url);
    while(l!=std::string::npos&&l<head.size()){size_t e=head.find("\r\n",l+2);std::string ln=head.substr(l+2,(e==std::string::npos?head.size():e)-l-2);auto c=ln.find(':');if(c!=std::string::npos){NV n;n.n=ln.substr(0,c);n.v=ln.substr(c+1);n.v.trim();rq.hs.push_back(n);}l=e;}
    size_t cl=rq.header("Content-Length").toInt();std::string ct=rq.header("Content-Type").s;while(body.size()<cl){ssize_t n=recv(fd,t,sizeof t,0);if(n<=0)return;body.append(t,n);}
    R*h=nullptr;std::string file=sdir+(url.back()=='/'?url+st.def:url);bool stat=false;
    if(rq.m==HTTP_GET&&sfs){for(auto s:{file+".gz",file}){File f=sfs->open(s.c_str());if(f&&!f.isDirectory()){auto*r=rq.beginResponse(200,"text/html");r->body=f.readString().s;if(s!=file)r->addHeader("Content-Encoding","gzip");rq.send(r);stat=true;break;}}}
    if(!stat){for(auto&x:rs)if((x.m&rq.m)&&(rq.u==x.uri.c_str()||rq.u.s.rfind(x.uri+"/",0)==0)){h=&x;break;}
      const size_t CH=1000;
      if(ct.rfind("multipart/form-data",0)==0){std::string bd="--"+ct.substr(ct.find("boundary=")+9);size_t p=0;while((p=body.find(bd,p))!=std::string::npos){p+=bd.size();if(body.compare(p,2,"--")==0)break;size_t e=body.find("\r\n\r\n",p),z=body.find("\r\n"+bd,e);std::string ph=body.substr(p,e-p),d=body.substr(e+4,z-e-4);auto fn=ph.find("filename=\"");
          if(fn!=std::string::npos&&h&&h->b){std::string nm=ph.substr(fn+10,ph.find('"',fn+10)-fn-10);size_t i=0;do{size_t n=std::min(CH,d.size()-i);h->b(&rq,nm.c_str(),i,(uint8_t*)d.data()+i,n,i+n>=d.size());i+=n;}while(i<d.size());}p=z+2;}}
      else if(ct.rfind("application/x-www-form-urlencoded",0)==0)params(rq,body,true);
      else if(h&&h->c)for(size_t i=0;i<body.size();i+=CH)h->c(&rq,(uint8_t*)&body[i],std::min(CH,body.size()-i),i,body.size());
      if(h)h->a(&rq);else if(nf)nf(&rq);}
    if(!rq.out)rq.send(501,"text/plain","Handler did not handle the request");
    auto&o=*rq.out;std::string r="HTTP/1.1 "+std::to_string(o.code)+" X\r\nConnection: close\r\nContent-Length: "+std::to_string(o.body.size())+"\r\n";if(o.type.size())r+="Content-Type: "+o.type+"\r\n";for(auto&x:o.h)r+=x.first+": "+x.second+"\r\n";r+="\r\n"+o.body;
    for(size_t i=0;i<r.size();){ssize_t n=::send(fd,r.data()+i,r.size()-i,MSG_NOSIGNAL);if(n<=0)break;i+=n;}}
  // مسار مسجَّل بعد مسار يبتلعه لن يُستدعى أبدًا على الجهاز
  void check(){for(size_t i=0;i<rs.size();i++)for(size_t j=0;j<i;j++)if((rs[j].m&rs[i].m)&&(rs[i].uri==rs[j].uri||rs[i].uri.rfind(rs[j].uri+"/",0)==0))fprintf(stderr,"SHADOWED %s by %s\n",rs[i].uri.c_str(),rs[j].uri.c_str());for(auto&x:rs)fprintf(stderr,"ROUTE %d %s\n",x.m,x.uri.c_str());}
  void begin(){check();int s=socket(AF_INET,SOCK_STREAM,0),y=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&y,sizeof y);sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(atoi(getenv("PORT")));a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);if(bind(s,(sockaddr*)&a,sizeof a)||listen(s,64)){perror("bind");_exit(3);}
    std::thread([this,s]{for(;;){int c=accept(s,0,0);if(c<0)continue;one(c);close(c);}}).detach();}
};
