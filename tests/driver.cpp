// SPDX-License-Identifier: GPL-2.0-only
// Test companion. Never packaged, never attempts to log in or broadcast.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QMainWindow>
#include <QDockWidget>
#include <QFile>
#include <QDir>
#include <QTimer>
#include <QPointer>
#include <QAbstractButton>
#include <QLabel>
#include <QJsonObject>
#include <QJsonDocument>
#include <QImage>
#include <QPainter>
#include <QLineEdit>
#include <QSlider>
#include <windows.h>
#include <QWindow>
#include <QTextStream>
OBS_DECLARE_MODULE()
namespace {
QPointer<QMainWindow> host;
QPointer<QDockWidget> dock;
QPointer<QWidget> panel;
QDir out;
int errors=0;
bool exited=false;
void check(bool ok, QString name) {
    QFile status(out.filePath("status.txt"));
    if(!status.open(QFile::WriteOnly|QFile::Append)){++errors;return;}
    status.write((QString(ok?"OK ":"FAIL ")+name+"\n").toUtf8());
    if(!ok) ++errors;
}
void finish() {
    check(!obs_frontend_streaming_active(),"no live stream");
    check(!obs_frontend_recording_active(),"no active recording on shutdown");
    check(!errors,"suite");
    if(host) host->close();
}
bool press(QString object) {
    auto *b=panel ? panel->findChild<QAbstractButton*>(object) : nullptr;
    bool ok=b && b->isVisibleTo(panel) && b->isEnabled();
    check(ok,"click "+object);
    if(ok) b->click();
    return ok;
}
void snap(QString name) {
    if(!panel) return;
    auto pm=panel->grab();
    check(pm.save(out.filePath(name+".png")),QString("image %1 %2 x %3").arg(name).arg(pm.width()).arg(pm.height()));
}
#include "roundtrip.hpp"
#include "chat-ui.hpp"
void simulateLogin(){
    press("tab1");press("login");
    QTimer::singleShot(670,host,[]{
        snap("offline-qr");
        check(!panel->findChild<QAbstractButton*>("login")->isVisibleTo(panel),"QR editor replaces welcome");
    });
    QTimer::singleShot(2250,host,[]{snap("offline-scanned");});
    QTimer::singleShot(4960,host,[]{
        snap("offline-editor");
        bool title=false;
        for(auto *e:panel->findChildren<QLineEdit*>())
            if(e->isVisibleTo(panel)&&e->text()=="今晚的游戏时间")title=true;
        check(title,"offline login and title editor");
        press("theme");
    });
    QTimer::singleShot(5500,host,[]{
        snap("offline-editor-night");press("tab0");
        check(panel->findChild<QAbstractButton*>("account")->text()=="直播间","offline account state propagated");
        press("theme");verifyChat();
    });
}
void begin() {
    dock=host->findChild<QDockWidget*>("rimliya.studio");
    if(qEnvironmentVariableIsSet("RIMLIYA_QA_CONTROL")){
        check(!dock && !obs_get_module("rimliya-obs"),"control: suite absent");
        finish();
        return;
    }
    check(dock,"dock registered");
    check(!obs_get_module("obs-kaibo") && !obs_get_module("win-spout") && !obs_get_module("distroav"),"standalone plugins absent");
    bool ndi=!qEnvironmentVariableIsSet("RIMLIYA_NO_NDI");
    for(auto key:{"spout_capture","win_spout_filter","ndi_source","ndi_filter","ndi_audiofilter","premultiplied_alpha_filter"}) {
        bool expect=QString(key).contains("spout") || ndi;
        check((obs_source_get_display_name(key)!=nullptr)==expect,QString("source type ")+key+(expect?" registered":" absent"));
    }
    for(auto key:{"spout_output","ndi_output"}) {
        auto *o=obs_get_output_by_name(QString(key).startsWith("spout")?"OBS Spout Output":"NDI Main Output");
        bool expect=QString(key).startsWith("spout") || ndi;
        check((o!=nullptr)==expect && (!o||!obs_output_active(o)),QString("output idle ")+key);
        obs_output_release(o);
    }
    if(!dock){finish();return;}
    panel=dock->widget()->findChild<QWidget*>("studioPanel");
    if(!panel) panel=dock->widget();
    dock->show();dock->raise();
    if(qEnvironmentVariableIsSet("RIMLIYA_QA_WIDE"))dock->setFixedWidth(358);
    if(qEnvironmentVariableIsSet("RIMLIYA_QA_NARROW"))dock->setFixedWidth(282);
    if(!ndi){
        for(auto key:{"route1","route2","addNDI","channel1","channel2"}){
            auto *b=panel->findChild<QAbstractButton*>(key);
            check(b&&!b->isEnabled(),QString("unavailable control disabled ")+key);
        }
    }
    host->resizeDocks({dock.data()},{378},Qt::Horizontal);
    host->resizeDocks({dock.data()},{760},Qt::Vertical);
    QTimer::singleShot(2250,host,[] {
        if(panel->property("night").toBool())press("theme");
        snap("overview");
        press("tab1");
    });
    QTimer::singleShot(2600,host,[]{snap("bilibili");press("tab2");});
    QTimer::singleShot(3020,host,[]{snap("routes");if(!qEnvironmentVariableIsSet("RIMLIYA_NO_NDI"))press("channel1");});
    QTimer::singleShot(3450,host,[]{snap("groups");press("tab0");press("theme");});
    QTimer::singleShot(3850,host,[]{snap("night");press("details");});
    QTimer::singleShot(4300,host,[]{snap("details");press("details");press("theme");
        if(qEnvironmentVariableIsSet("RIMLIYA_QA_ROUNDTRIP")||qEnvironmentVariableIsSet("RIMLIYA_QA_NDI"))roundTrip();
        else if(qEnvironmentVariableIsSet("RIMLIYA_QA_BILI"))simulateLogin();
        else if(qEnvironmentVariableIsSet("RIMLIYA_QA_CHAT"))verifyChat();else finish();});
}
void eventHandler(obs_frontend_event e,void*) {
    if(e==OBS_FRONTEND_EVENT_EXIT) exited=true;
    if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING) QTimer::singleShot(1200,host,begin);
}
}
bool obs_module_load(){
    if (!QCoreApplication::arguments().contains("--portable") || !qEnvironmentVariableIsSet("RIMLIYA_QA_OUT")) return false;
    out=QDir(qEnvironmentVariable("RIMLIYA_QA_OUT"));
    host=static_cast<QMainWindow*>(obs_frontend_get_main_window());
    if(!host || !out.exists()) return false;
    obs_frontend_add_event_callback(eventHandler,nullptr);
    return true;
}
void obs_module_unload(){if(!exited)obs_frontend_remove_event_callback(eventHandler,nullptr);}

