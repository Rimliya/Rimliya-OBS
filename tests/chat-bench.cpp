// SPDX-License-Identifier: GPL-2.0-only
// Synthetic Qt test. No account, external network, actual room, OBS or capture devices.
#include "../src/chat-ui.hpp"
#include "app/controller.hpp"
#include "chat-feed.hpp"
#include "widgets.hpp"
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLineEdit>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QTimer>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <semaphore>
#include <windows.h>

static QDir profile;
static std::counting_semaphore<> requests{0};
static std::atomic<int> delivered{0};
char *obs_module_config_path(const char *name){return _strdup(profile.filePath(name).toUtf8().constData());}

void studio::chat::subscribe(qint64, const Client &client){
    using namespace std::chrono_literals;
    int id=0;
    auto message=[&]{
        auto key=QString::number(++id);
        return Line{"观众"+QString::number(id%16),id%2?"弹幕样式预览 "+key:"这个窗口可以移到第二块屏幕吗？",key};
    };
    QList<Line> history;
    for(int i=0;i<100;++i)history.append(message());
    client.status("已连接 · 演示",true);
    client.messages(std::move(history));
    while(!client.cancelled()){
        if(!requests.try_acquire_for(150ms))continue;
        client.messages({message()});
        ++delivered;
    }
}
struct PaintCount: QObject {
    int value=0;
    bool eventFilter(QObject*,QEvent *e) override {
        if(e->type()==QEvent::Paint)++value;
        return false;
    }
};
static double cpuSeconds(){
    FILETIME create,exit,kernel,user;
    if(!GetProcessTimes(GetCurrentProcess(),&create,&exit,&kernel,&user))qFatal("GetProcessTimes");
    auto ticks=[](FILETIME t){return (quint64(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    return (ticks(user)+ticks(kernel))*1e-7;
}
static void runFor(int ms){
    QEventLoop loop;
    QTimer::singleShot(ms,Qt::PreciseTimer,&loop,&QEventLoop::quit);
    loop.exec();
}
struct Test { const char *name; int interval; bool dock,overlay; QSize size{384,300}; };

int main(int argc,char **argv){
    QApplication app(argc,argv);
    app.setQuitOnLastWindowClosed(false);
    const bool smoke=app.arguments().contains("--smoke");
    QTemporaryDir dir;
    if(!dir.isValid())qFatal("Temporary profile unavailable");
    profile=dir.path();
    studio::ink.select(false);
    kaibo::LiveController controller;
    QScrollArea host;
    host.setAttribute(Qt::WA_DontShowOnScreen);
    host.setWidgetResizable(true);
    host.resize(358,708);
    auto *body=new QWidget;
    auto *page=studio::column(body,12,8);
    page->setAlignment(Qt::AlignTop);
    host.setWidget(body);
    studio::createChatPage(page,&controller);
    auto *view=body->findChild<QWidget*>("chatView");
    QWidget *overlay=nullptr;
    for(QWidget *w:QApplication::topLevelWidgets())if(w->objectName()=="floatingDanmaku")overlay=w;
    if(!view||!overlay)qFatal("Chat widgets unavailable");
    overlay->setAttribute(Qt::WA_DontShowOnScreen);
    PaintCount dockPaint,floatPaint;
    view->installEventFilter(&dockPaint);
    overlay->installEventFilter(&floatPaint);
    auto press=[&](const char *key){body->findChild<QAbstractButton*>(key)->click();};
    auto *entry=body->findChild<QLineEdit*>("chatRoom");
    entry->setText("12345");entry->textEdited(entry->text());press("chatConnect");
    host.show();press("showChat");runFor(900);
    if(view->property("messageCount").toInt()!=100||!view->property("online").toBool())qFatal("Fixture did not initialize");
    const int cores=int(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    const QList<Test> cases={
        {"idle",0,true,true},{"dock10",100,true,false},{"overlay10",100,false,true},
        {"both1",1000,true,true},{"both10",100,true,true},{"both30",33,true,true},
        {"large10",100,true,true,{640,540}}
    };
    std::puts("run,case,dpr,cores,seconds,cpu_seconds,cpu_percent,messages,dock_paints,overlay_paints");
    bool ok=true;
    for(int pass=0;pass<(smoke?1:2);++pass){
        for(qsizetype i=0;i<cases.size();++i){
            auto t=cases[pass?cases.size()-1-i:i];
            if(smoke&&t.interval>100)continue;
            host.setVisible(t.dock);
            if(overlay->isVisible()!=t.overlay)press("showChat");
            overlay->resize(t.size);
            QTimer packets;
            packets.setTimerType(Qt::PreciseTimer);
            QObject::connect(&packets,&QTimer::timeout,&app,[]{requests.release();});
            if(t.interval)packets.start(t.interval);
            runFor(1250);
            if(host.isVisible()!=t.dock||overlay->isVisible()!=t.overlay)qFatal("Unexpected window state");
            dockPaint.value=floatPaint.value=0;
            const int before=delivered.load();
            QElapsedTimer time;time.start();
            const auto start=cpuSeconds();
            runFor(smoke?4000:12000);
            const double cpu=cpuSeconds()-start,elapsed=time.nsecsElapsed()/1e9;
            packets.stop();
            const int n=delivered.load()-before;
            std::printf("%d,%s,%.3f,%d,%.5f,%.7f,%.5f,%d,%d,%d\n",pass+1,t.name,
                host.devicePixelRatioF(),cores,elapsed,cpu,100.*cpu/elapsed/cores,n,dockPaint.value,floatPaint.value);
            std::fflush(stdout);
            if(t.interval&&(n<1||(t.dock&&dockPaint.value<n*.85)||(t.overlay&&floatPaint.value<n*.85)))ok=false;
            if((!t.dock&&dockPaint.value)||(!t.overlay&&floatPaint.value))ok=false;
            runFor(150);
        }
    }
    studio::closeChatWindow(body);
    return ok?0:1;
}
