// SPDX-License-Identifier: GPL-2.0-only
// In-process HTTP fixture, linked only by the separate offline-studio QA build.
// No network API, no real login, no API that starts a stream.
#include "app/curl_transport.hpp"
#include <obs-module.h>
namespace kaibo {
CurlTransport::~CurlTransport()=default;
void CurlTransport::globalInit(){}
HttpResponse CurlTransport::send(const HttpRequest &r) {
    static int polls=0;
    auto match=[&](const char *part){return r.url.find(part)!=std::string::npos;};
    HttpResponse response{};
    response.status=200;
    std::string data;
    if(match("/qrcode/generate")){
        blog(LOG_INFO,"[rim-test] offline login initiated");
        polls=0;
        data=R"({"url":"https://example.invalid/offline-test","qrcode_key":"simulation"})";
    }else if(match("/qrcode/poll")){
        if(!polls++)data=R"({"code":86090})";
        else{
            response.setCookies={"SESSDATA=RIM_FAKE_SESSION_ONLY","bili_jct=fixture","DedeUserID=12"};
            data=R"({"code":0,"url":""})";
        }
    }else if(match("/finger/spi"))data=R"({"b_3":"offline-test","b_4":"offline-test"})";
    else if(match("/web-interface/nav"))data=R"({"isLogin":true,"mid":12,"uname":"离线演示","face":""})";
    else if(match("/room_id_by_uid"))data=R"({"room_id":12345})";
    else if(match("/Room/get_info"))data=R"({"room_id":12345,"live_status":0,"title":"今晚的游戏时间","area_id":86,"area_name":"主机游戏","parent_area_id":2,"parent_area_name":"游戏","attention":0,"online":0})";
    else if(match("/RoomNews/get"))data=R"({"content":"当前使用离线测试数据"})";
    else if(match("/Area/getList"))data=R"([{"id":2,"name":"游戏","list":[{"id":"86","name":"主机游戏","parent_id":"2","parent_name":"游戏"}]}])";
    else{
        blog(LOG_ERROR,"[rim-test] blocked unsupported offline request");
        response.status=403;response.body=R"({"code":403})";return response;
    }
    response.body="{\"code\":0,\"data\":"+data+"}";
    return response;
}
}
