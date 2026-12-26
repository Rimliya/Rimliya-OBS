// SPDX-License-Identifier: GPL-2.0-only
#include <winsock2.h>
#include "chat-feed.hpp"
#include <curl/curl.h>
#include <zlib.h>
#include <brotli/decode.h>
#include <QtEndian>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QThread>
#include <QUrl>
#include <memory>
#include <algorithm>
#include <array>

namespace studio::chat {
namespace {
constexpr int maxWire=2*1024*1024,maxExpanded=8*1024*1024;
QString clean(QString s,int maxChars) {
    static const QRegularExpression control(QStringLiteral("[\\x{0000}-\\x{001F}\\x{007F}-\\x{009F}\\x{2028}-\\x{202E}\\x{2066}-\\x{2069}]"));
    s.replace(control," ");s=s.simplified();
    if(s.size()>maxChars){
        s.truncate(maxChars);
        if(!s.isEmpty()&&s.back().isHighSurrogate())s.chop(1);
        s.append("…");
    }
    return s;
}
bool decode(const char *data,int size,int depth,int &budget,int &packets,Packet &result) {
    if(depth>3||size<16)return false;
    while(size){
        if(size<16||--packets<0)return false;
        const auto len=qFromBigEndian<quint32>(data);
        const auto head=qFromBigEndian<quint16>(data+4);
        const auto ver=qFromBigEndian<quint16>(data+6);
        const auto op=qFromBigEndian<quint32>(data+8);
        if(head<16||head>len||len>quint32(size))return false;
        const char *body=data+head;
        const int bytes=int(len-head);
        if(op==3)result.pong=true;
        else if(op==5&&ver==2) {
            if(!bytes||budget<=0)return false;
            z_stream zs{};
            zs.next_in=(Bytef*)body;zs.avail_in=bytes;
            if(inflateInit(&zs)!=Z_OK)return false;
            QByteArray raw;
            int rc=Z_OK;
            std::array<Bytef,32768> block;
            while(rc==Z_OK){
                zs.next_out=block.data();zs.avail_out=unsigned(block.size());
                rc=inflate(&zs,Z_NO_FLUSH);
                int got=int(block.size()-zs.avail_out);
                if((budget-=got)<0){inflateEnd(&zs);return false;}
                raw.append(reinterpret_cast<const char*>(block.data()),got);
            }
            inflateEnd(&zs);
            if(rc!=Z_STREAM_END||!decode(raw.data(),int(raw.size()),depth+1,budget,packets,result))return false;
        }else if(op==5&&ver==3) {
            if(!bytes||budget<=0)return false;
            auto release=&BrotliDecoderDestroyInstance;
            std::unique_ptr<BrotliDecoderState,decltype(release)> state(BrotliDecoderCreateInstance(nullptr,nullptr,nullptr),release);
            if(!state)return false;
            const uint8_t *input=reinterpret_cast<const uint8_t*>(body);
            size_t remaining=size_t(bytes);
            QByteArray raw;
            std::array<uint8_t,32768> buf;
            for(;;) {
                uint8_t *output=buf.data();
                size_t available=buf.size();
                auto rc=BrotliDecoderDecompressStream(state.get(),&remaining,&input,&available,&output,nullptr);
                int got=int(buf.size()-available);
                if((budget-=got)<0)return false;
                raw.append(reinterpret_cast<const char*>(buf.data()),got);
                if(rc==BROTLI_DECODER_RESULT_SUCCESS)break;
                if(rc!=BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT||got<=0)return false;
            }
            if(remaining||!decode(raw.data(),int(raw.size()),depth+1,budget,packets,result))return false;
        }else if(op==5&&ver>3) return false;
        else if(op==8||op==5){
            auto v=QJsonDocument::fromJson(QByteArray::fromRawData(body,bytes)).object();
            if(op==8){
                if(v["code"].toInt(-1)==0)result.authenticated=true;else result.denied=true;
            }else{
                ++result.events;
                const auto cmd=v["cmd"].toString().section(':',0,0);
                if(cmd=="DANMU_MSG"&&result.lines.size()<256){
                    auto info=v["info"].toArray();
                    auto meta=info.at(0).toArray();
                    auto user=info.at(2).toArray();
                    Line msg{clean(user.at(1).toString(),28),clean(info.at(1).toString(),260),{}};
                    if(msg.user.isEmpty())msg.user="观众";
                    if(!msg.text.isEmpty()){
                        const auto stamp=meta.at(4).toInteger();
                        if(stamp)msg.key=QString::number(stamp)+"/"+QString::number(meta.at(5).toInteger())+"/"+msg.user+"/"+msg.text;
                        result.lines.push_back(std::move(msg));
                    }
                }
            }
        }
        size-=int(len);data+=len;
    }
    return true;
}

using Handle=std::unique_ptr<CURL,decltype(&curl_easy_cleanup)>;
using Headers=std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)>;
size_t appendResponse(char *ptr,size_t a,size_t b,void *user){
    auto *bytes=static_cast<QByteArray*>(user);
    const size_t n=a*b;
    if(n>maxWire||size_t(bytes->size())+n>maxWire)return 0;
    bytes->append(ptr,qsizetype(n));return n;
}
struct RequestGuard {
    const Client &client;
    QElapsedTimer handshake;
    bool connecting=false;
};
int abortCheck(void *user,curl_off_t,curl_off_t,curl_off_t,curl_off_t){
    auto &guard=*static_cast<RequestGuard*>(user);
    return guard.client.cancelled()||(guard.connecting&&guard.handshake.elapsed()>8500)?1:0;
}
struct PublicRoom {
    const Client &client;
    RequestGuard guard{client};
    Handle handle{curl_easy_init(),curl_easy_cleanup};
    QByteArray referer;
    QString error;
    bool transient=false;
    void configure(const QByteArray &url){
        auto h=handle.get();curl_easy_reset(h);
        curl_easy_setopt(h,CURLOPT_URL,url.constData());
        curl_easy_setopt(h,CURLOPT_REFERER,referer.constData());
        curl_easy_setopt(h,CURLOPT_USERAGENT,"RimliyaStudio/0.1 (OBS Studio integration)");
        curl_easy_setopt(h,CURLOPT_FOLLOWLOCATION,0L);
        curl_easy_setopt(h,CURLOPT_SSL_VERIFYPEER,1L);
        curl_easy_setopt(h,CURLOPT_SSL_VERIFYHOST,2L);
        curl_easy_setopt(h,CURLOPT_NOSIGNAL,1L);
        curl_easy_setopt(h,CURLOPT_CONNECTTIMEOUT_MS,5000L);
        curl_easy_setopt(h,CURLOPT_TIMEOUT_MS,8000L);
        curl_easy_setopt(h,CURLOPT_NOPROGRESS,0L);
        curl_easy_setopt(h,CURLOPT_XFERINFODATA,&guard);
        curl_easy_setopt(h,CURLOPT_XFERINFOFUNCTION,abortCheck);
    }
    QJsonObject fetch(QByteArray url,bool nav=false) {
        if(!handle||client.cancelled()){error="连接已关闭";return {};}
        QByteArray raw;
        configure(url);
        auto h=handle.get();
        curl_easy_setopt(h,CURLOPT_ACCEPT_ENCODING,"");
        curl_easy_setopt(h,CURLOPT_WRITEFUNCTION,appendResponse);
        curl_easy_setopt(h,CURLOPT_WRITEDATA,&raw);
        curl_easy_setopt(h,CURLOPT_COOKIEFILE,""); // anonymous in-memory session for this worker only
        const auto rc=curl_easy_perform(h);
        long http=0;curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&http);
        if(rc!=CURLE_OK||http<200||http>=300){
            error=rc==CURLE_OK?QString("B 站请求失败 · HTTP %1").arg(http):"无法连接 B 站，请检查网络";
            transient=(http>=500||rc==CURLE_COULDNT_CONNECT||rc==CURLE_COULDNT_RESOLVE_HOST||rc==CURLE_OPERATION_TIMEDOUT);
            return {};
        }
        auto obj=QJsonDocument::fromJson(raw).object();
        const int code=obj["code"].toInt(-9999);
        if(code!=0&&!(nav&&code==-101)) {
            error=code==-352?"B 站暂不可用 · 请稍后重试":QString("B 站未返回数据 · %1").arg(code);
            return {};
        }
        return obj["data"].toObject();
    }
    QByteArray serverInfoUrl(qint64 room){
        // Public web client's standard WBI request signature for a numeric query.
        const auto data=fetch("https://api.bilibili.com/x/web-interface/nav",true);
        if(!error.isEmpty())return {};
        auto params=data["wbi_img"].toObject();
        QByteArray material;
        for(auto name:{"img_url","sub_url"}) {
            auto part=QFileInfo(QUrl(params[name].toString()).path()).baseName().toLatin1();
            if(part.size()!=32){error="弹幕接口参数不可用";return {};}
            material.append(part);
        }
        constexpr int order[]{46,47,18,2,53,8,23,32,15,50,10,31,58,3,45,35,
                              27,43,5,49,33,9,42,19,29,28,14,39,12,38,41,13};
        QByteArray key;
        for(int i:order)key.append(material[i]);
        const auto query="id="+QByteArray::number(room)+"&type=0&wts="+QByteArray::number(QDateTime::currentSecsSinceEpoch());
        const auto id=QCryptographicHash::hash(query+key,QCryptographicHash::Md5).toHex();
        return "https://api.live.bilibili.com/xlive/web-room/v1/index/getDanmuInfo?"+query+"&w_rid="+id;
    }
    bool send(quint32 op,const QByteArray &body) {
        auto bytes=frame(op,body);
        size_t written=0;
        auto rc=curl_ws_send(handle.get(),bytes.data(),size_t(bytes.size()),&written,0,CURLWS_BINARY);
        if(rc==CURLE_OK&&written==size_t(bytes.size()))return true;
        error="弹幕心跳发送失败";
        return false;
    }
    void run(qint64 input,int attempt) {
        referer="https://live.bilibili.com/"+QByteArray::number(input);
        const auto init=fetch("https://api.live.bilibili.com/room/v1/Room/room_init?id="+QByteArray::number(input));
        if(!error.isEmpty())return;
        const auto room=init["room_id"].toInteger();
        if(room<=0||init["is_hidden"].toBool()||init["is_locked"].toBool()||init["encrypted"].toBool()){
            error="直播间不存在或未公开";return;
        }
        const auto url=serverInfoUrl(room);
        if(!error.isEmpty())return;
        const auto data=fetch(url);
        if(!error.isEmpty())return;
        const auto token=data["token"].toString();
        QList<QByteArray> peers;
        for(auto item:data["host_list"].toArray()){
            const auto row=item.toObject();
            auto host=row["host"].toString().toLower();
            static const QRegularExpression validHost(R"(^[a-z0-9-]+(?:\.[a-z0-9-]+)*\.chat\.bilibili\.com$)");
            const int port=row["wss_port"].toInt();
            if((port==443||port==2245)&&validHost.match(host).hasMatch())
                peers<<(host.toLatin1()+":"+QByteArray::number(port));
        }
        if(token.isEmpty()||peers.isEmpty()){error="B 站未提供可用的弹幕连接";return;}
        if(client.cancelled())return;
        client.status("正在连接弹幕服务器",false);
        auto target="wss://"+peers.at(attempt%peers.size())+"/sub";
        configure(target);
        auto h=handle.get();
        Headers head(curl_slist_append(nullptr,"Origin: https://live.bilibili.com"),curl_slist_free_all);
        curl_easy_setopt(h,CURLOPT_HTTPHEADER,head.get());
        curl_easy_setopt(h,CURLOPT_CONNECT_ONLY,2L);
        // The upgrade has a deadline, the connected stream lives until cancelled.
        guard.handshake.start();guard.connecting=true;
        curl_easy_setopt(h,CURLOPT_TIMEOUT_MS,0L);
        curl_easy_setopt(h,CURLOPT_COOKIE,nullptr);
        curl_easy_setopt(h,CURLOPT_COOKIELIST,"ALL");
        const auto rc=curl_easy_perform(h);
        guard.connecting=false;
        if(rc!=CURLE_OK){transient=true;error="实时通道连接失败";return;}
        QJsonObject auth{{"uid",0},{"roomid",room},{"protover",3},{"platform","web"},{"type",2},{"key",token},{"buvid",""}};
        if(!send(7,QJsonDocument(auth).toJson(QJsonDocument::Compact))){
            transient=true;error="实时通道连接中断";return;
        }
        QElapsedTimer age;age.start();
        qint64 nextBeat=0,lastBeat=0;
        QByteArray dataBuf;
        std::array<char,16384> buffer;
        bool joined=false;
        curl_socket_t socket=CURL_SOCKET_BAD;
        curl_easy_getinfo(h,CURLINFO_ACTIVESOCKET,&socket);
        while(!client.cancelled()){
            const auto now=age.elapsed();
            if((!joined&&now>12000)||(joined&&now-lastBeat>70000))break;
            if(joined&&now>=nextBeat){
                if(!send(2,"[object Object]"))break;
                nextBeat=now+22000;
            }
            size_t taken=0;const curl_ws_frame *meta=nullptr;
            auto result=curl_ws_recv(h,buffer.data(),buffer.size(),&taken,&meta);
            if(result==CURLE_AGAIN){
                WSAPOLLFD p{socket,POLLRDNORM,0};
                if(socket==CURL_SOCKET_BAD||WSAPoll(&p,1,150)<0)QThread::msleep(80);
                continue;
            }
            if(result!=CURLE_OK||!meta||(meta->flags&CURLWS_CLOSE)){
                error="弹幕连接已断开";break;
            }
            if(meta->flags&(CURLWS_PING|CURLWS_PONG))continue;
            if(taken+size_t(dataBuf.size())>maxWire){error="弹幕数据过大";return;}
            dataBuf.append(buffer.data(),qsizetype(taken));
            if(meta->bytesleft>0||(meta->flags&CURLWS_CONT))continue;
            Packet pkt;
            if(!unpack(dataBuf,pkt)){error="弹幕数据格式不受支持";return;}
            dataBuf.clear();
            if(pkt.denied){error="B 站未允许本次连接";return;}
            if(pkt.authenticated&&!joined){
                joined=true;lastBeat=age.elapsed();
                client.status(QString("已连接 · %1").arg(room),true);
            }
            if(client.received)client.received(pkt.events);
            if(pkt.pong){lastBeat=age.elapsed();if(client.heartbeat)client.heartbeat();}
            if(joined&&!pkt.lines.empty())client.messages(std::move(pkt.lines));
        }
        transient=true;if(error.isEmpty())error="弹幕连接已中断";
    }
};
}
QByteArray frame(quint32 op,const QByteArray &body,quint16 ver) {
    QByteArray message(16,0);
    qToBigEndian(quint32(body.size()+16),message.data());
    qToBigEndian(quint16(16),message.data()+4);
    qToBigEndian(ver,message.data()+6);
    qToBigEndian(op,message.data()+8);
    qToBigEndian(quint32(1),message.data()+12);
    message+=body;return message;
}
bool unpack(const QByteArray &data,Packet &result) {
    result={};
    if(data.size()>maxWire)return false;
    int budget=maxExpanded,packets=1024;
    return decode(data.data(),int(data.size()),0,budget,packets,result);
}
void subscribe(qint64 room,const Client &c) {
    for(int attempt=0;attempt<4&&!c.cancelled();attempt++){
        PublicRoom link{c};
        c.status(attempt?QString("正在重连 · %1/3").arg(attempt):"正在查找直播间",false);
        link.run(room,attempt);
        if(c.cancelled())break;
        if(!link.transient||attempt==3){c.status(link.error,false);break;}
        c.status(link.error+"，稍后重连",false);
        for(int i=0;i<(25<<attempt)&&!c.cancelled();i++)QThread::msleep(100);
    }
}
}
