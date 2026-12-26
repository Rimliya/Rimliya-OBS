// SPDX-License-Identifier: GPL-2.0-only
// Included only inside the private test driver's namespace. All frames originate
// from an empty test scene and a local, private OBS color source.
obs_source_t *swatch=nullptr,*receiver=nullptr;
obs_sceneitem_t *colorItem=nullptr;
QByteArray tx;
static bool outputActive(const char *id) {
    auto *o=obs_get_output_by_name(id);
    bool on=o && obs_output_active(o);obs_output_release(o);
    return on;
}
static QLineEdit *entry(int i) {
    return panel->findChild<QLineEdit*>(QString("outputName%1").arg(i));
}
static void change(int i,const QString &s) {
    auto *e=entry(i);
    e->selectAll();e->insert(s);
    QMetaObject::invokeMethod(e,"textEdited",Qt::DirectConnection,Q_ARG(QString,s));
}
static QColor readReceiver() {
    QColor result;
    if(!receiver)return result;
    obs_queue_task(OBS_TASK_GRAPHICS,[](void *p){
        auto &color=*static_cast<QColor*>(p);
        obs_enter_graphics();
        auto *render=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
        auto *stage=gs_stagesurface_create(32,18,GS_BGRA);
        if(render&&stage&&gs_texrender_begin(render,32,18)) {
            vec4 blank{};gs_clear(GS_CLEAR_COLOR,&blank,1.f,0);
            gs_ortho(0,1920,0,1080,-100,100);
            obs_source_video_render(receiver);
            gs_texrender_end(render);
            gs_stage_texture(stage,gs_texrender_get_texture(render));
            uint32_t step=0;uint8_t *data=nullptr;
            if(gs_stagesurface_map(stage,&data,&step)) {
                const auto *px=data+step*9+16*4;
                color=QColor(px[2],px[1],px[0]);
                gs_stagesurface_unmap(stage);
            }
        }
        gs_stagesurface_destroy(stage);gs_texrender_destroy(render);
        obs_leave_graphics();
    },&result,true);
    return result;
}
static void gallery() {
    const QStringList files{"active","bilibili","groups"};
    QList<QImage> frames;
    int w=0,h=0;
    for(const auto &n:files){
        auto frame=QImage(out.filePath(n+".png"));
        if(frame.isNull()){check(false,"capture "+n);return;}
        w+=frame.width();h=qMax(h,frame.height());frames<<frame;
    }
    // Pixel-for-pixel Qt view captures, without compositing test values or mock data.
    QImage image(w+96,h+48,QImage::Format_RGB32);image.fill(QColor("#343941"));
    QPainter painter(&image);
    int x=24;
    for(const auto &frame:frames){
        painter.drawImage(x,24,frame);
        x+=frame.width()+24;
    }
    painter.end();
    check(image.save(out.filePath("preview.png")),"gallery of native panel views");
}
#include "ndi-loop.hpp"
static void roundTrip(){
    auto *ss=obs_frontend_get_current_scene();
    auto *scene=ss?obs_scene_from_source(ss):nullptr;
    bool empty=scene!=nullptr;
    if(scene)obs_scene_enum_items(scene,[](obs_scene_t*,obs_sceneitem_t*,void *data){
        *static_cast<bool*>(data)=false;return false;
    },&empty);
    auto *folder=obs_frontend_get_current_record_output_path();
    QString labPath=QDir(QCoreApplication::applicationDirPath()+"/../../media").canonicalPath();
    bool local=folder&&!labPath.isEmpty()&&QDir(QString::fromUtf8(folder)).canonicalPath().compare(labPath,Qt::CaseInsensitive)==0;
    bfree(folder);
    check(empty&&local&&!obs_frontend_recording_active()&&!obs_frontend_streaming_active(),"empty lab scene and private recording path");
    if(errors){obs_source_release(ss);finish();return;}
    obs_data_t *settings=obs_data_create();
    obs_data_set_int(settings,"width",1920);obs_data_set_int(settings,"height",1080);
    obs_data_set_int(settings,"color",0xff2020ef);
    swatch=obs_source_create_private("color_source_v3","Lab solid",settings);
    obs_data_release(settings);
    if(swatch)colorItem=obs_scene_add(scene,swatch);
    obs_source_release(ss);
    check(swatch&&colorItem,"synthetic 1080p red source");
    if(!colorItem){obs_source_release(swatch);finish();return;}

    if(qEnvironmentVariableIsSet("RIMLIYA_QA_NDI")){loopNdi();return;}
    press("tab2");press("channel0");
    const QString original=entry(0)->text();
    change(0,"invalid/name");press("saveRoutes");
    auto *message=panel->findChild<QLabel*>("notice");
    check(message->text().contains("特殊符号"),"invalid sender name refused");
    press("undoRoutes");check(entry(0)->text()==original,"undo edit restores active name");
    if(!qEnvironmentVariableIsSet("RIMLIYA_NO_NDI")){
        press("channel2");change(2,entry(1)->text());press("saveRoutes");
        check(message->text().contains("需要不同"),"duplicate NDI names refused");
        press("undoRoutes");press("channel0");
    }
    tx="RimLab_"+QByteArray::number(QCoreApplication::applicationPid());
    change(0,tx);press("tab0");press("route0");
    check(!outputActive("OBS Spout Output")&&message->text().contains("尚未保存"),"unsaved output blocked");
    press("saveRoutes");press("tab0");
    if(errors){obs_sceneitem_remove(colorItem);obs_source_release(swatch);finish();return;}
    press("route0");
    const int extra=qEnvironmentVariableIsSet("RIMLIYA_QA_STEADY")?24000:0;
    const int warm=extra?2450:0;
    QTimer::singleShot(warm,host,[]{press("record");});
    QTimer::singleShot(1650+warm,host,[]{
        check(outputActive("OBS Spout Output"),"Spout output active");
        check(obs_frontend_recording_active(),"real OBS recording active");
        auto *settings=obs_data_create();
        obs_data_set_string(settings,"spoutsenders",tx.constData());
        receiver=obs_source_create_private("spout_capture","Local test receiver",settings);
        obs_data_release(settings);
        check(receiver,"Spout receiver created");
        if(receiver)obs_source_inc_showing(receiver);
    });
    QTimer::singleShot(3830+warm,host,[]{
        check(receiver&&obs_source_get_width(receiver)==1920&&obs_source_get_height(receiver)==1080,"Spout receiver 1920 x 1080");
        auto c=readReceiver();check(c.isValid()&&c.red()>150&&c.blue()<80&&c.green()<80,"Spout red pixel "+c.name());
        auto *s=obs_source_get_settings(swatch);
        obs_data_set_int(s,"color",0xffee8020);obs_source_update(swatch,s);obs_data_release(s);
        press("theme");
    });
    if(extra){
        QTimer::singleShot(5150+warm,host,[]{
            const auto frames=obs_get_total_frames(),lagged=obs_get_lagged_frames();
            const auto skipped=video_output_get_skipped_frames(obs_get_video());
            auto *t=new QTimer(host);t->setTimerType(Qt::PreciseTimer);t->setSingleShot(true);
            QObject::connect(t,&QTimer::timeout,host,[t,frames,lagged,skipped]{
                const auto total=obs_get_total_frames()-frames;
                const auto lag=obs_get_lagged_frames()-lagged;
                const auto skip=video_output_get_skipped_frames(obs_get_video())-skipped;
                check(total>1050 && obs_frontend_recording_active() && outputActive("OBS Spout Output"),
                    QString("steady 20s: attempts %1, rendering lag %2, skipped %3").arg(total).arg(lag).arg(skip));
                t->deleteLater();
            });
            t->start(20000);
        });
    }
    QTimer::singleShot(6470+extra+warm,host,[]{
        auto c=readReceiver();check(c.isValid()&&c.red()<80&&c.blue()>150&&c.green()>70,"Spout changed to blue "+c.name());
        check(!outputActive("NDI Main Output")&&!outputActive("NDI Preview Output"),"both LAN outputs remain inactive");
        snap("active");gallery();
        if(receiver){obs_source_dec_showing(receiver);obs_source_release(receiver);receiver=nullptr;}
        press("route0");
        if(obs_frontend_recording_active()){
            press("record");
            check(obs_frontend_recording_active()&&panel->findChild<QAbstractButton*>("record")->text()=="确认停止","recording waits for stop confirmation");
            snap("confirm");press("record");
        }else check(false,"recording remained active");
    });
    QTimer::singleShot(8940+extra+warm,host,[]{
        check(!outputActive("OBS Spout Output"),"Spout stopped");
        check(!obs_frontend_recording_active(),"recording stopped");
        char *file=obs_frontend_get_last_recording();
        QFileInfo media(file?QString::fromUtf8(file):"");bfree(file);
        check(media.isFile()&&media.size()>1024,"recording saved");
        if(media.isFile()) {
            QFile f(out.filePath("recording.txt"));
            if(f.open(QFile::WriteOnly))f.write(media.fileName().toUtf8());
        }
        obs_sceneitem_remove(colorItem);obs_source_release(swatch);swatch=nullptr;
        press("theme");press("tab2");press("channel0");
        change(0,"OBS_Spout");press("saveRoutes");press("tab0");
        QTimer::singleShot(400,host,finish);
    });
}
