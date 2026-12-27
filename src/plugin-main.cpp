// SPDX-License-Identifier: GPL-2.0-only
#include "panel.hpp"
#include "chat-ui.hpp"
#include "app/controller.hpp"
#include "app/worker.hpp"
#include "app/obs_frontend_compat.hpp"
#include "main-output.h"
#include "preview-output.h"
#include "ndi/config.h"
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include <QAction>
#include <QCoreApplication>
#include <QDockWidget>
#include <QDir>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>
#include <QVBoxLayout>

OBS_DECLARE_MODULE()
OBS_MODULE_AUTHOR("Rimliya OBS integration contributors")
OBS_MODULE_USE_DEFAULT_LOCALE("rimliya-obs", "en-US")
const char *obs_module_name() { return "Rimliya Studio"; }
const char *obs_module_description() { return "B 站开播、Spout2 与 NDI® 收发控制台"; }
extern "C" {
int LOG_LEVEL=LOG_INFO;
const char *PLUGIN_NAME="rimliya-obs";
const char *PLUGIN_DISPLAY_NAME="Rimliya Studio";
const char *PLUGIN_VERSION="1.2.1"; // Kaibo's About panel reads this symbol.
void obs_log(int level,const char *format,...) {
    if (level > LOG_INFO) return;
    va_list args;
    va_start(args,format);
    const QByteArray tag = QByteArray("[rimliya] ") + format;
    blogva(level,tag.constData(),args);
    va_end(args);
}
}
namespace {
constexpr auto id="rimliya.studio";
QPointer<QDockWidget> dock;
QPointer<QMainWindow> host;
QPointer<QWidget> panel;
Capabilities caps;
bool initialized=false, changing=false, ready=false, exiting=false;
QString conflict() {
    // OBS 33 uses the portable plugin root INSTEAD of the system library in portable mode.
    QDir root(QCoreApplication::applicationDirPath()+"/../..");
    char *p=obs_module_config_path("");
    QString cfg = QDir::cleanPath(QString::fromUtf8(p?p:""));
    bfree(p);
    const bool portable=QCoreApplication::arguments().contains("--portable")
        || QCoreApplication::arguments().contains("-p")
        || root.exists("portable_mode") || root.exists("portable_mode.txt")
        || cfg.startsWith(root.absoluteFilePath("config/"), Qt::CaseInsensitive);
    QStringList roots{portable ? root.absoluteFilePath("plugins") :
        qEnvironmentVariable("ProgramData")+"/obs-studio/plugins",
        root.absoluteFilePath("obs-plugins/64bit"),qEnvironmentVariable("OBS_PLUGINS_PATH"),
        qEnvironmentVariable("OBS_LEGACY_PLUGINS_PATH")};
    for (auto key : {"obs-kaibo", "win-spout", "distroav", "obs-ndi"}) {
        if(auto mod=obs_get_module(key)) return QString::fromUtf8(obs_get_module_binary_path(mod));
        const QString n=key, f=n+".dll";
        for(const auto &r:roots) if(!r.isEmpty()) {
            for(const QString &rel : {n+"/"+f, n+"/bin/64bit/"+f, f}) {
                const QString file = QDir(r).absoluteFilePath(rel);
                if(QFileInfo(file).isFile()) return QDir::cleanPath(file);
            }
        }
    }
    for(auto key:{"spout_capture","win_spout_filter","ndi_source","ndi_filter","ndi_audiofilter","premultiplied_alpha_filter"})
        if(obs_source_get_display_name(key)) return key;
    for(size_t idx=0;;++idx){
        const char *n=nullptr;
        if(!obs_enum_output_types(idx,&n)) break;
        if(!strcmp(n,"spout_output")||!strcmp(n,"ndi_output")||!strcmp(n,"test_ndi_output")) return n;
    }
    return {};
}
void closeRoutes() {
    if (ready && !caps.ndiVersion.isEmpty()) {
        main_output_close();
        preview_output_close();
    }
    ready=false;
}
void initRoutes() {
    if (ready || changing || exiting || !host) return;
    if (!caps.ndiVersion.isEmpty()) {
        // A fresh session starts with no NDI transmission. Do not resume a
        // prior LAN broadcast on startup or after restoring a portable profile.
        auto *c=Config::Current();
        c->OutputEnabled=c->PreviewOutputEnabled=false;
        main_output_init();
        preview_output_init();
    }
    ready=true;
}
void onEvent(obs_frontend_event e,void*) {
    switch(e) {
    case OBS_FRONTEND_EVENT_FINISHED_LOADING:
        if (host) QTimer::singleShot(0,host.data(),[] {
            initRoutes();
            auto *u=obs_frontend_get_user_config();
            if(!dock||!host||!u||exiting) return;
            bool first=!config_get_bool(u,"RimliyaStudio","Placed");
            kaibo::obsfrontend::ensureDockManaged(host,dock,id,first);
            if (first) {
                host->resizeDocks({dock.data()},{366},Qt::Horizontal);
                config_set_bool(u,"RimliyaStudio","Placed",true);
                config_save(u);
            }
        });
        break;
    case OBS_FRONTEND_EVENT_PROFILE_CHANGING: changing=true; closeRoutes(); break;
    case OBS_FRONTEND_EVENT_PROFILE_CHANGED: changing=false; initRoutes(); break;
    case OBS_FRONTEND_EVENT_EXIT:
        exiting=true;
        if (panel) { panel->setEnabled(false); studio::closeChatWindow(panel); }
        closeRoutes();
        break;
    default: break;
    }
}
}
bool outputsReady(){ return ready && !exiting; }
bool obs_module_load() {
#ifdef RIM_OFFLINE_BUILD
    if(!qEnvironmentVariableIsSet("RIMLIYA_QA_BILI") || !QCoreApplication::arguments().contains("--portable"))return false;
    obs_log(LOG_INFO,"Offline test build, Bili transport disabled");
#else
    if(qEnvironmentVariableIsSet("RIMLIYA_QA_BILI"))return false;
#endif
    host=static_cast<QMainWindow*>(obs_frontend_get_main_window());
    if(!host) return false;
    auto duplicate=conflict();
    if(!duplicate.isEmpty()) {
        obs_log(LOG_ERROR,"Conflict: %s. Use a clean portable OBS with the suite only.",qPrintable(duplicate));
        return false;
    }
    // Establish the dock before registering source types. A declined dock
    // must never leave dangling callbacks in libobs.
    auto *container=new QWidget;
    const auto r=kaibo::obsfrontend::registerDock(host,container,id,QStringLiteral("Rimliya Studio"));
    if (!r) { delete container; return false; }
    dock=r.dockWidget;
    obs_enter_graphics();
    caps.spoutVideo=gs_get_device_type()==GS_DEVICE_DIRECT3D_11;
    obs_leave_graphics();
    startSpoutModule();
    caps.ndiVersion=startNdiModule();
    kaibo::worker::start();
    auto *controller=new kaibo::LiveController(host);
    panel=createPanel(controller,caps);
    auto *layout=new QVBoxLayout(container);
    layout->setContentsMargins(0,0,0,0);
    layout->addWidget(panel);
    if(auto *a=static_cast<QAction*>(obs_frontend_add_tools_menu_qaction("Rimliya Studio"))) {
        QObject::connect(a,&QAction::triggered,container,[]{
            if (host && dock) {
                kaibo::obsfrontend::ensureDockManaged(host,dock,id,true);
                kaibo::obsfrontend::showDock(dock);
            }
        });
    }
    obs_frontend_add_event_callback(onEvent,nullptr);
    initialized=true;
    obs_log(LOG_INFO,"Studio 0.1.1 | Kaibo 1.2.1+ | Spout2 1.15.0 static D3D11=%d | DistroAV 6.2.2 NDI=%s",
            caps.spoutVideo,qPrintable(caps.ndiVersion.isEmpty()?QStringLiteral("unavailable"):caps.ndiVersion));
    return true;
}
void obs_module_unload() {
    if(!initialized) return;
    if(!exiting) obs_frontend_remove_event_callback(onEvent,nullptr);
    closeRoutes();
    stopBili(exiting);
    stopSpoutModule(exiting);
    stopNdiModule();
    initialized=false;
    obs_log(LOG_INFO,"Studio unloaded");
}

