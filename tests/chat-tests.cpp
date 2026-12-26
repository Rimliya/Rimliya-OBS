// SPDX-License-Identifier: GPL-2.0-only
#include "chat-feed.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QTextStream>
#include <curl/curl.h>
#include <zlib.h>
#include <cstdio>
using namespace studio::chat;
static int fails=0;
static void expect(bool ok,const char *name){
    std::printf("%s %s\n",ok?"OK":"FAIL",name);if(!ok)++fails;
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    Packet p;
    auto text=frame(5,R"({"cmd":"DANMU_MSG:4:0:2","info":[[0,0,0,0,1234,10],"你好\n世界",[0,"测试用户"]]})",0);
    auto ok=frame(8,R"({"code":0})");
    auto denied=frame(8,R"({"code":-1})");
    expect(unpack(ok,p)&&p.authenticated&&!p.denied,"auth acknowledgement");
    expect(unpack(denied,p)&&!p.authenticated&&p.denied,"denial handled");
    expect(unpack(text,p)&&p.lines.size()==1&&p.lines[0].user=="测试用户"&&p.lines[0].text=="你好 世界","Chinese + normalized text");
    auto both=text+frame(3,QByteArray(4,'\0'))+text;
    auto compressed=qCompress(both).mid(4);
    expect(unpack(frame(5,compressed,2),p)&&p.lines.size()==2&&p.pong,"zlib and concatenated packets");
    expect(!unpack(frame(5,compressed.chopped(4),2),p),"truncated zlib rejected");
    expect(!unpack(text.chopped(2),p),"truncated frame rejected");
    expect(!unpack(QByteArray(16,0),p),"zero length frame rejected");
    expect(!unpack(QByteArray(2097153,0),p),"wire limit");
    expect(!unpack(frame(5,qCompress(QByteArray(8*1024*1024+1,'x')).mid(4),2),p),"inflation limit");
    expect(unpack(frame(5,R"({"cmd":"DANMU_MSG","info":[]})",0),p)&&p.lines.empty(),"missing user and body");
    expect(unpack(frame(5,R"({"cmd":"SEND_GIFT"})",0),p)&&p.lines.empty(),"non-chat events ignored");
    if(argc==3&&QString::fromUtf8(argv[1])=="--public-room") {
        auto id=QByteArray(argv[2]).toLongLong();
        if(id<=0)return 2;
        QElapsedTimer elapsed;elapsed.start();
        bool joined=false;int heartbeat=0,count=0,sessionBeats=0,events=0,packets=0;
        curl_global_init(CURL_GLOBAL_DEFAULT);
        subscribe(id,{
            [&]{return elapsed.elapsed()>52000 || sessionBeats>=2;},
            [&](QString s,bool connected){if(connected)sessionBeats=0;joined|=connected;std::printf("%lld ms state %s\n",elapsed.elapsed(),s.toUtf8().constData());std::fflush(stdout);},
            [&](QList<Line> a){count+=int(a.size());},
            [&]{++heartbeat;++sessionBeats;std::printf("heartbeat %d\n",heartbeat);std::fflush(stdout);},
            [&](int n){++packets;events+=n;}
        });
        std::printf("packets %d events %d messages %d\n",packets,events,count);
        expect(joined&&sessionBeats>=2,"public WSS login and two heartbeats (no message text stored)");
        curl_global_cleanup();
    }
    return fails?1:0;
}
