// SPDX-License-Identifier: GPL-2.0-only
// Synthetic Qt test. No account, external network, actual room, OBS or capture devices.
#include "../src/chat-ui.hpp"
#include "app/controller.hpp"
#include "chat-feed.hpp"
#include "widgets.hpp"
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QLineEdit>
#include <QTextStream>
#include <QWheelEvent>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <semaphore>
#include <thread>
#include <windows.h>

namespace {
using Clock=std::chrono::steady_clock;
using Instant=Clock::time_point;
struct Timing {
    Instant submitted,dock,floating;
};
constexpr int historySize=100;
std::array<Timing,16384> timings{};
struct Traffic { int packets,hz,batch; bool varied=false; };
Traffic traffic{};
std::binary_semaphore startTraffic{0};
std::atomic<int> delivered{historySize};
// A per-process waitable timer keeps the synthetic reader independent of
// GUI timers without changing the Windows system timer resolution.
class PacketClock {
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
public:
    ~PacketClock(){if(timer)CloseHandle(timer);}
    void waitUntil(Instant due){
        const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(due-Clock::now()).count();
        if(ns<=0)return;
        LARGE_INTEGER timeout;
        timeout.QuadPart=-std::max<qint64>(1,ns/100);
        if(timer&&SetWaitableTimer(timer,&timeout,0,nullptr,nullptr,FALSE)&&
            WaitForSingleObject(timer,2000)==WAIT_OBJECT_0)return;
        std::this_thread::sleep_until(due);
    }
};
QDir profile;

// Only the benchmark target calls this observer. Count a message once, after
// the paint event that really drew it returns, even if Qt combined updates.
struct Canvas {
    QWidget *widget=nullptr;
    int paints=0;
    qsizetype peak=0;
    QList<int> ids;
};
Canvas dock,floating;
class BenchApp:public QApplication {
public:
    using QApplication::QApplication;
    bool notify(QObject *receiver,QEvent *event) override {
        if(event->type()!=QEvent::Paint || (receiver!=dock.widget && receiver!=floating.widget))
            return QApplication::notify(receiver,event);
        auto &canvas=receiver==dock.widget?dock:floating;
        canvas.ids.clear();
        ++canvas.paints;
        const bool result=QApplication::notify(receiver,event);
        const auto now=Clock::now();
        for(int id:canvas.ids){
            auto &entry=timings.at(id);
            auto &time=receiver==dock.widget?entry.dock:entry.floating;
            if(time==Instant{})time=now;
        }
        return result;
    }
};
}
namespace studio {
void chatBenchVisible(const QString &key,bool overlay,qsizetype bytes){
    auto &canvas=overlay?floating:dock;
    canvas.peak=std::max(canvas.peak,bytes);
    canvas.ids.append(key.toInt());
}
}
char *obs_module_config_path(const char *name){return _strdup(profile.filePath(name).toUtf8().constData());}

void studio::chat::subscribe(qint64, const Client &client){
    using namespace std::chrono_literals;
    PacketClock clock;
    int id=0;
    auto message=[&]{
        auto key=QString::number(++id);
        return Line{"观众"+QString::number(id%16),id%2?"弹幕样式预览 "+key:"这个窗口可以移到第二块屏幕吗？",key};
    };
    QList<Line> history;
    for(int i=0;i<historySize;++i)history.append(message());
    client.status("已连接 · 演示",true);
    client.messages(std::move(history));
    while(!client.cancelled()){
        if(!startTraffic.try_acquire_for(100ms))continue;
        const auto plan=traffic;
        if(!plan.batch){
            client.messages({{"重复","不应显示",QString::number(id)}});
            continue;
        }
        std::minstd_rand sequence(27122026);
        const auto jitter=[&]{return std::chrono::microseconds(int(sequence()%70001)-35000);};
        auto lastOffset=std::chrono::microseconds::zero();
        auto due=Clock::now();
        const auto baseInterval=std::chrono::nanoseconds(plan.hz?1000000000LL/plan.hz:0);
        for(int packet=0;packet<plan.packets && !client.cancelled();++packet){
            // The simulated reader is independent of the UI event loop. A busy
            // old renderer must not get less work because it missed a timer.
            // Prevent OS scheduling pauses from creating artificial bursts.
            // A true back-to-back burst is exercised separately with hz == 0.
            // Optional phase jitter avoids sampling every 100 ms at the same
            // phase of the Windows process-time accounting clock.
            const auto nextOffset=plan.varied?jitter():lastOffset;
            const auto interval=baseInterval+nextOffset-lastOffset;
            lastOffset=nextOffset;
            if(plan.hz)clock.waitUntil(due);
            QList<Line> batch;
            for(int i=0;i<plan.batch;++i)batch.append(message());
            const auto now=Clock::now();
            due=std::max(due+interval,now+interval*3/4);
            for(int i=0;i<plan.batch;++i)timings.at(id-i).submitted=now;
            client.messages(std::move(batch));
            delivered.store(id);
        }
    }
}
static quint64 cpuCycles(){
    ULONG64 cycles;
    if(!QueryProcessCycleTime(GetCurrentProcess(),&cycles))qFatal("QueryProcessCycleTime");
    return cycles;
}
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
struct Test { const char *name; int hz; bool dock,overlay; QSize size{384,300}; int batch=1; };
static bool metrics(int first,int last,bool enabled,Instant Timing::*field){
    QList<double> values;
    for(int i=first;i<=last;++i){
        const auto &row=timings.at(i);
        if(row.*field==Instant{})continue;
        values.append(std::chrono::duration<double,std::milli>(row.*field-row.submitted).count());
    }
    std::sort(values.begin(),values.end());
    const auto pct=[&](int n){return values.isEmpty()?0.0:values.at((n*values.size()+99)/100-1);};
    std::printf(",%d,%.4f,%.4f,%.4f,%.4f",int(values.size()),pct(50),pct(95),pct(99),pct(100));
    return values.size()==(enabled?last-first+1:0);
}

int main(int argc,char **argv){
    BenchApp app(argc,argv);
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
    dock.widget=view;floating.widget=overlay;
    auto press=[&](const char *key){body->findChild<QAbstractButton*>(key)->click();};
    auto *entry=body->findChild<QLineEdit*>("chatRoom");
    entry->setText("12345");entry->textEdited(entry->text());press("chatConnect");
    host.show();press("showChat");runFor(900);
    if(view->property("messageCount").toInt()!=100||!view->property("online").toBool()){
        std::fprintf(stderr,"Fixture did not initialize\n");
        studio::closeChatWindow(body);return 2;
    }

    if(app.arguments().contains("--verify")||app.arguments().contains("--burst")){
        bool passed=true;
        auto check=[&](bool ok,const char *label){
            passed=passed&&ok;
            std::printf("%s %s\n",ok?"PASS":"FAIL",label);
        };
        auto send=[](int count){
            traffic={1,1,count};startTraffic.release();runFor(180);
        };
        QWheelEvent wheel({40,40},view->mapToGlobal(QPoint(40,40)),{},{0,120},Qt::NoButton,
            Qt::NoModifier,Qt::NoScrollPhase,false);
        if(!app.arguments().contains("--burst")){
            QApplication::sendEvent(view,&wheel);runFor(100);
            check(dock.ids.value(0)==99,"scroll back by one");
            send(2);
            check(dock.ids.value(0)==99&&floating.ids.value(0)==102,"pinned history and live overlay at capacity");
            const int before=dock.paints+floating.paints;
            send(0);
            check(dock.paints+floating.paints==before,"no repaint for duplicate packet");
            QMouseEvent click(QEvent::MouseButtonDblClick,{40,40},view->mapToGlobal(QPoint(40,40)),
                Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(view,&click);runFor(100);
            check(dock.ids.value(0)==102,"double click returns to latest");
            press("chatClear");runFor(100);
            check(dock.ids.empty()&&floating.ids.empty(),"clear invalidates both displays");
            press("showChat");runFor(100);
            const int hidden=floating.paints;
            send(1);
            check(floating.paints==hidden&&dock.ids.value(0)==103,"hidden overlay stays idle");
            press("showChat");runFor(100);
            check(floating.ids.size()==1&&floating.ids.first()==103,"reopening shows only current messages");
            press("lockChat");runFor(120);send(2);
            check(floating.ids.value(0)==105&&floating.ids.value(1)==104,"locked overlay receives both rows");
        }
        // Replay a delayed reader delivering 27 separate packets back to back.
        // A finite window cannot show 27 lines at once, but every row must be
        // in the original order and the overlay must immediately show the last.
        const int prev=delivered.load();
        const int count=view->property("messageCount").toInt();
        traffic={27,0,1};startTraffic.release();runFor(220);
        check(view->property("messageCount").toInt()==std::min(100,count+27)&&dock.ids.value(0)==prev+27&&floating.ids.value(0)==prev+27,
              "burst of 27 packets keeps latest in both windows");
        bool complete=true;
        for(int expected=prev+27;expected>=prev;--expected){
            if(dock.ids.value(0)!=expected){complete=false;break;}
            QApplication::sendEvent(view,&wheel);
            view->repaint();QApplication::processEvents();
        }
        check(complete&&floating.ids.value(0)==prev+27,"all 27 burst messages in order in history while overlay follows latest");
        const auto &last=timings.at(prev+27);
        std::printf("Last burst message reached overlay in %.3f ms\n",
            std::chrono::duration<double,std::milli>(last.floating-last.submitted).count());
        if(app.arguments().contains("--burst")){
            studio::closeChatWindow(body);
            return passed?0:1;
        }
        check(dock.peak>0&&dock.peak<=2*1024*1024&&floating.peak>0&&floating.peak<=8*1024*1024,"cache bounds");
        studio::closeChatWindow(body);
        return passed?0:1;
    }
    const int cores=int(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    QList<Test> cases={
        {"idle",0,true,true},{"dock10",10,true,false},{"overlay10",10,false,true},
        {"both1",1,true,true},{"both10",10,true,true},{"both30",30,true,true},
        {"large10",10,true,true,{640,540}},{"batch30",15,true,true,{384,300},2}
    };
    const auto arguments=app.arguments();
    const bool varied=arguments.contains("--varied");
    if(varied)cases={{"varied10",10,true,true}};
    else if(arguments.contains("--stress"))cases={{"both60",60,true,true},{"large30",30,true,true,{640,540}}};
    QFile trace;
    QTextStream samples(&trace);
    for(const auto &argument:arguments)if(argument.startsWith("--trace=")){
        trace.setFileName(argument.mid(8));
        if(!trace.open(QIODevice::WriteOnly|QIODevice::NewOnly))qFatal("Cannot create event trace");
        samples<<"run,case,id,arrival_ms,dock_ms,overlay_ms\n";
        samples.setRealNumberNotation(QTextStream::FixedNotation);
        samples.setRealNumberPrecision(5);
    }
    const bool reverse=arguments.contains("--reverse-order");
    const bool single=smoke||varied||reverse||arguments.contains("--forward");
    const int seconds=smoke?3:varied?60:12;
    std::puts("run,case,dpr,cores,seconds,cpu_seconds,cpu_percent,messages,dock_paints,overlay_paints,"
        "dock_seen,dock_p50_ms,dock_p95_ms,dock_p99_ms,dock_max_ms,"
        "overlay_seen,overlay_p50_ms,overlay_p95_ms,overlay_p99_ms,overlay_max_ms,dock_cache_bytes,overlay_cache_bytes,cpu_cycles");
    bool ok=true;
    for(int pass=0;pass<(single?1:2);++pass){
        const bool backward=reverse||pass!=0;
        for(qsizetype i=0;i<cases.size();++i){
            auto t=cases[backward?cases.size()-1-i:i];
            if(smoke&&(t.hz<=1||(t.hz==10&&!t.overlay)))continue;
            host.setVisible(t.dock);
            if(overlay->isVisible()!=t.overlay)press("showChat");
            overlay->resize(t.size);
            auto replay=[&](int duration){
                const int expected=delivered.load()+t.hz*duration*t.batch;
                if(t.hz){
                    traffic={t.hz*duration,t.hz,t.batch,varied};
                    startTraffic.release();
                }
                runFor(duration*1000);
                for(int i=0;i<750&&delivered.load()!=expected;++i)runFor(20);
                if(delivered.load()==expected)return true;
                std::fprintf(stderr,"Incomplete input in %s\n",t.name);
                return false;
            };
            if(!replay(1)){studio::closeChatWindow(body);return 2;}
            runFor(100);
            if(host.isVisible()!=t.dock||overlay->isVisible()!=t.overlay||overlay->size()!=t.size)
                qFatal("Unexpected window state");
            dock.paints=floating.paints=0;
            dock.peak=floating.peak=0;
            const int before=delivered.load();
            QElapsedTimer time;time.start();
            const auto start=cpuSeconds();
            const auto cycles=cpuCycles();
            if(!replay(seconds)){studio::closeChatWindow(body);return 2;}
            // Include the final paint if the GUI was busy when the timer fired.
            runFor(50);
            const double cpu=cpuSeconds()-start,elapsed=time.nsecsElapsed()/1e9;
            const auto work=cpuCycles()-cycles;
            const int last=delivered.load();
            std::printf("%d,%s,%.3f,%d,%.5f,%.7f,%.5f,%d,%d,%d",backward?2:1,t.name,
                host.devicePixelRatioF(),cores,elapsed,cpu,100.*cpu/elapsed/cores,last-before,dock.paints,floating.paints);
            ok=metrics(before+1,last,t.dock,&Timing::dock)&&ok;
            ok=metrics(before+1,last,t.overlay,&Timing::floating)&&ok;
            std::printf(",%lld,%lld,%llu\n",static_cast<long long>(dock.peak),static_cast<long long>(floating.peak),work);
            if(trace.isOpen()){
                for(int id=before+1;id<=last;++id){
                    const auto &event=timings.at(id);
                    auto ms=[](Instant a,Instant b){return std::chrono::duration<double,std::milli>(a-b).count();};
                    samples<<(backward?2:1)<<','<<t.name<<','<<id<<','<<ms(event.submitted,timings.at(before+1).submitted)<<',';
                    if(event.dock!=Instant{})samples<<ms(event.dock,event.submitted);
                    samples<<',';
                    if(event.floating!=Instant{})samples<<ms(event.floating,event.submitted);
                    samples<<'\n';
                }
                samples.flush();
                if(samples.status()!=QTextStream::Ok)qFatal("Cannot save event trace");
            }
            std::fflush(stdout);
            if(((!t.dock||!t.hz)&&dock.paints)||((!t.overlay||!t.hz)&&floating.paints))ok=false;
        }
    }
    studio::closeChatWindow(body);
    return ok?0:1;
}
