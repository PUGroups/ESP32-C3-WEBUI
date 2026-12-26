#pragma once
// WiFiClient حقيقي فوق مقابس النظام كي يُختبر MQTT مع وسيط حقيقي
#include "Client.h"
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#define WL_CONNECTED 3
struct WiFi_{int status(){return WL_CONNECTED;}IPAddress localIP(){return IPAddress();}int RSSI(){return -50;}};extern WiFi_ WiFi;
struct WiFiClient:Client{int fd=-1;
int connect(const char*,uint16_t p)override{stop();fd=socket(AF_INET,SOCK_STREAM,0);sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(p);a.sin_addr.s_addr=htonl(0x7f000001);if(::connect(fd,(sockaddr*)&a,sizeof a)){stop();return 0;}return 1;}
int connect(IPAddress,uint16_t p)override{return connect("",p);}
size_t write(uint8_t c)override{return write(&c,1);}size_t write(const uint8_t*b,size_t n)override{ssize_t r=fd<0?-1:send(fd,b,n,MSG_NOSIGNAL);return r<0?0:r;}
int available()override{int n=0;if(fd>=0)ioctl(fd,FIONREAD,&n);return n;}int read()override{uint8_t c;return read(&c,1)==1?c:-1;}int read(uint8_t*b,size_t n)override{return fd<0?-1:recv(fd,b,n,0);}
void flush()override{}void stop()override{if(fd>=0)close(fd);fd=-1;}
uint8_t connected()override{if(fd<0)return 0;if(available())return 1;pollfd p{fd,POLLIN,0};if(::poll(&p,1,0)>0&&!available()){stop();return 0;}return 1;}operator bool()override{return fd>=0;}};
