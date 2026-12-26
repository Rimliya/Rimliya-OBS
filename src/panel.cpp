// SPDX-License-Identifier: GPL-2.0-only
#include "panel.hpp"
#include "widgets.hpp"
#include "chat-ui.hpp"
#include "app/controller.hpp"
#include "app/obs_frontend_compat.hpp"
#include "win-spout-config.h"
#include "ndi/config.h"
#include "ndi/main-output.h"
#include "ndi/preview-output.h"
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QDesktopServices>
#include <QDir>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPointer>
#include <QRegularExpression>
#include <QFileInfo>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QUrl>
#include <QTimer>
#include <array>
#include <functional>

namespace studio {
using Live=kaibo::LiveController;
using Fn=std::function<void()>;
class Heading final:public QWidget {
public:
    Heading(){setFixedHeight(42);}
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        icon(p,Glyph::Logo,{14,21},26,ink.sun);
        type(p,{35,0,105,40},"RIMLIYA",17,ink.white,800);
        type(p,{111,2,62,40},"STUDIO",11,QColor("#aab4bc"),600,Qt::AlignVCenter|Qt::AlignLeft,true);
        if(width()>=249) type(p,{double(width()-78),1,78,40},QTime::currentTime().toString("HH:mm:ss"),12,ink.white,500,right,true);
    }
};
class Artwork final:public QWidget {
public:
    Artwork(){setFixedHeight(160);}
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;clip.addRoundedRect(rect(),13,13);p.setClipPath(clip);
        QLinearGradient bg(0,0,width(),height()); bg.setColorAt(0,QColor("#171b21"));bg.setColorAt(1,QColor("#3a4851"));
        p.fillRect(rect(),bg);terrain(p,rect(),40);
        p.setBrush(ink.sun);p.setPen(Qt::NoPen);p.drawEllipse(QPointF(width()*.5,79),46,46);
        p.save();p.translate(width()*.5,78);p.rotate(-9);
        icon(p,Glyph::Tv,{0,0},54,ink.coal);p.restore();
        for(auto side:{-1,1}) {
            p.save();p.translate(width()*.5,79);p.scale(side,1);
            for(int i=0;i<3;i++) {
                p.setPen(QPen(alpha(ink.sun,210-i*56),2.5,Qt::SolidLine,Qt::RoundCap));
                p.drawArc(QRect(-58-i*11,-58-i*11,116+i*22,116+i*22),-275,550);
            }
            p.restore();
        }
        type(p,{14,9,170,20},"BILIBILI   /   LIVE",10,ink.white,550,Qt::AlignVCenter|Qt::AlignLeft,true);
        type(p,{double(width()-116),132,102,18},"KAIBO  1.2.1+",10,ink.white,500,right,true);
    }
};
class Stack : public QStackedWidget {
public:
    using QStackedWidget::QStackedWidget;
    QSize minimumSizeHint()const override{return {235,100};}
    QSize sizeHint()const override{return {344,604};}
};
static const std::array<QString,3> routes{"Spout2","NDI 主画面","NDI 预览"};
static const std::array<Glyph,3> marks{Glyph::Share,Glyph::Network,Glyph::Preview};
static const std::array<QString,3> hints{"本机共享纹理","局域网 · 含声音","局域网 · 预览画面"};
static bool running(int i) {
    if(!i)return spout_output_active();
    auto *o=obs_get_output_by_name(i==1?"NDI Main Output":"NDI Preview Output");
    const bool active=o && obs_output_active(o);obs_output_release(o);return active;
}
class Panel final : public QWidget {
    Live *live;
    const Capabilities caps;
    Heading *heading;
    Stack *pages,*bili;
    QStackedWidget *routePanels;
    Button *choices[3]{};
    Button *tabs[4]{},*themeButton,*recButton,*accountButton,*details,*recordFolder;
    QLabel *notice,*profile,*disk,*detailText,*sources,*ndiLink;
    QLabel *status[3]{};
    QLineEdit *names[3]{},*groups[2]{};
    Toggle *toggles[3]{},*autoSpout,*continuous,*program,*preview;
    Monitor *monitor;
    Line room,record;
    QTimer clock,fade;
    bool dark=false;
    QString recordPath;
    bool pendingRec=false;
    bool recordConfirm=false;
    QTimer confirmExpiry;
    std::array<bool,3> transitioning{};
    bool currentProfileDirty=false;
    int diskTicks=0;
    bool readyNdi() const {return !caps.ndiVersion.isEmpty();}
    Button *action(QString id,QString text,Fn fn,Button::Variant mode=Button::Normal,Glyph icon=Glyph::None,int width=0) {
        auto *b=new Button(id,text,mode,icon);
        if(width)b->setFixedWidth(width);
        connect(b,&QAbstractButton::clicked,this,[fn=std::move(fn)]{fn();});return b;
    }
    QVBoxLayout *page(Stack *s) {
        auto *area=new QScrollArea;
        area->setWidgetResizable(true);area->setFrameShape(QFrame::NoFrame);area->setObjectName("scroll");
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);area->viewport()->setObjectName("well");
        auto *body=new QWidget;body->setObjectName("body");
        auto *l=column(body,12,8);l->setAlignment(Qt::AlignTop);
        area->setWidget(body);s->addWidget(area);
        return l;
    }
    void notify(QString text,bool error=false) {
        notice->setText(text);
        notice->setStyleSheet(QString("color:%1; background:%2; padding:8px 12px;font: 12px 'Microsoft YaHei UI';").arg(
            (error?ink.danger:ink.ok).name(),ink.paper.name()));
        notice->show();fade.start(5400);
    }
    void go(int n) {
        if(n==1) syncBili();
        tabs[n]->setChecked(true);pages->setCurrentIndex(n);
        recordConfirm=false;
        refresh(false);
    }
    void syncBili(){
        auto &s=live->state();
        bool welcome=s.auth==Live::Auth::SignedOut && s.qr==Live::QrPhase::Idle;
        bili->setCurrentIndex(welcome?0:1);
    }
    void createOverview(){
        auto *l=page(pages);
        monitor=new Monitor;l->addWidget(monitor);
        detailText=label("","details");detailText->setWordWrap(true);detailText->hide();l->addWidget(detailText);
        connect(monitor,&QAbstractButton::clicked,this,[this]{
            detailText->setVisible(detailText->isHidden());refresh(false);
        });
        details=action("details","性能详情",[this]{monitor->click();},Button::Link,Glyph::Stats);
        section(l,"直播与录制","CONTROL",details);
        auto *tile=card(l);
        room=item(tile,Glyph::Tv,"哔哩哔哩","未登录");
        accountButton=action("account","去登录",[this]{go(1);},Button::Primary,Glyph::None,78);
        room.box->addWidget(accountButton);
        record=item(tile,Glyph::Record,"本地录制","就绪",QColor("#ea505c"));
        recButton=action("record","开始录制",[this]{toggleRecording();},Button::Normal,Glyph::None,78);
        record.box->addWidget(recButton);
        section(l,"信号输出","OUTPUT",action("editRoutes","设置",[this]{go(2);},Button::Link,Glyph::Mixer));
        auto *outputs=card(l);
        for(int i=0;i<3;++i){
            auto line=item(outputs,marks[i],routes[i],hints[i]);
            status[i]=line.sub;
            auto *t=toggles[i]=new Toggle(QString("route%1").arg(i),routes[i]+" 输出");
            line.box->addWidget(t);
            connect(t,&QAbstractButton::clicked,this,[this,i](bool enable){toggleRoute(i,enable);});
        }
        auto *bottom=new QWidget;auto *foot=row(bottom,4,6);
        disk=label("","caption");foot->addWidget(disk,1);
        recordFolder=action("folder","录像目录",[this]{
            if(recordPath.isEmpty()||!QDesktopServices::openUrl(QUrl::fromLocalFile(recordPath)))notify("无法打开当前录像目录",true);
        },Button::Link,Glyph::Folder);
        foot->addWidget(recordFolder);l->addWidget(bottom);
        l->addStretch(1);
    }
    void createLive(){
        bili=new Stack;pages->addWidget(bili);
        auto *l=page(bili);
        l->addWidget(new Artwork);
        auto *c=card(l);auto *base=new QWidget;
        auto *copy=column(base,16,8);
        auto *title=label("连接哔哩哔哩","big");title->setAlignment(Qt::AlignCenter);copy->addWidget(title);
        auto *msg=label("扫码登录后，可设置直播标题和分区，\n在此面板开播或关播。","bodyText");
        msg->setAlignment(Qt::AlignCenter);msg->setWordWrap(true);copy->addWidget(msg);
        auto *sign=action("login","获取登录二维码",[this]{
            live->startQrLogin();syncBili();
        },Button::Primary,Glyph::Scan);sign->setFixedHeight(40);copy->addSpacing(6);copy->addWidget(sign);
        c->layout()->addWidget(base);
        section(l,"开播准备","PREFLIGHT",action("biliChat","看弹幕",[this]{go(3);},Button::Link,Glyph::Chat));
        auto *list=card(l);
        item(list,Glyph::Shield,"登录信息仅保存在本机","使用 Windows DPAPI 加密");
        item(list,Glyph::Tv,"手动开播","登录或切换页面不会自动推流");
        profile=label("","caption");profile->setAlignment(Qt::AlignCenter);l->addWidget(profile);
        l->addStretch(1);
        bili->addWidget(buildBili(live,bili));
        connect(live,&Live::changed,this,[this]{syncBili();refresh(false);},Qt::QueuedConnection);
        connect(live,&Live::qrChanged,this,[this]{syncBili();},Qt::QueuedConnection);
    }
    QLineEdit *field(QString id,QString placeholder,QString text) {
        auto *e=new QLineEdit(text);e->setObjectName(id);e->setProperty("studioEntry",true);e->setPlaceholderText(placeholder);
        e->setAccessibleName(placeholder);e->setMaxLength(128);e->setMinimumWidth(50);e->setFixedHeight(32);
        connect(e,&QLineEdit::textEdited,this,[this]{currentProfileDirty=true;});
        connect(e,&QLineEdit::returnPressed,this,[this]{saveRoutes();});return e;
    }
    Toggle *option(QWidget *box,QString name,QString key,bool val) {
        auto *t=new Toggle(key,name);t->setChecked(val);
        item(box,Glyph::None,name).box->addWidget(t);
        connect(t,&QAbstractButton::clicked,this,[this]{currentProfileDirty=true;});return t;
    }
    void selectRoute(int i) {
        choices[i]->setChecked(true);routePanels->setCurrentIndex(i);
    }
    void revertRoutes(){
        auto *sp=win_spout_config::get();auto *cfg=Config::Current(false);
        names[0]->setText(sp->spout_output_name);names[1]->setText(cfg->OutputName);names[2]->setText(cfg->PreviewOutputName);
        groups[0]->setText(cfg->OutputGroups);groups[1]->setText(cfg->PreviewOutputGroups);
        autoSpout->setChecked(sp->auto_start);continuous->setChecked(sp->continuous_broadcast);
        program->setChecked(cfg->TallyProgramEnabled);preview->setChecked(cfg->TallyPreviewEnabled);
        currentProfileDirty=false;notice->hide();
    }
    void createSignals(){
        auto *l=page(pages);
        section(l,"接收画面","INPUT");
        auto *src=card(l);
        for(int i=0;i<2;++i){
            bool enabled=i?readyNdi():caps.spoutVideo;
            auto t=item(src,marks[i],i?"NDI® 来源":"Spout2 来源", enabled?"添加到当前场景":i?"需要运行库 6.3+":"需要 Direct3D 11");
            auto *btn=action(i?"addNDI":"addSpout","添加",[this,i]{addSource(i);},Button::Normal,Glyph::Plus,70);
            btn->setEnabled(enabled);t.box->addWidget(btn);
        }
        sources=label("","caption");l->addWidget(sources);
        section(l,"发送设置","OUTPUT",action("undoRoutes","撤销编辑",[this]{revertRoutes();},Button::Link,Glyph::Back));
        auto *rail=new QFrame;rail->setObjectName("choiceRail");auto *bar=row(rail,0,2);
        bar->setContentsMargins(3,3,3,3);
        auto *buttons=new QButtonGroup(this);
        for(int i=0;i<3;i++) {
            auto *btn=choices[i]=action(QString("channel%1").arg(i),routes[i],[this,i]{selectRoute(i);},Button::Choice);
            btn->setFixedHeight(29);btn->setCheckable(true);btn->setEnabled(!i||readyNdi());buttons->addButton(btn,i);
            bar->addWidget(btn,i?11:9);
        }
        l->addWidget(rail);
        routePanels=new QStackedWidget;routePanels->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        l->addWidget(routePanels);
        auto *sp=win_spout_config::get();
        auto *cfg=Config::Current();
        const QStringList list{sp->spout_output_name,cfg->OutputName,cfg->PreviewOutputName};
        const QStringList grp{cfg->OutputGroups,cfg->PreviewOutputGroups};
        for(int i=0;i<3;++i){
            auto *page=new QWidget;auto *form=column(page,0,0);routePanels->addWidget(page);
            auto *group=card(form);
            auto *settings=new QWidget;auto *rows=column(settings,12,5);
            auto *name=label(i?"发送名称与分组":"发送名称","key");
            name->setFixedHeight(19);rows->addWidget(name);
            names[i]=field(QString("outputName%1").arg(i),routes[i]+" 发送名称",list[i]);
            names[i]->setEnabled(!i||readyNdi());rows->addWidget(names[i]);
            if (i) {
                auto *e=groups[i-1]=field(QString("groups%1").arg(i),"分组（可选，逗号分隔）",grp[i-1]);
                e->setEnabled(readyNdi());rows->addWidget(e);
            }
            group->layout()->addWidget(settings);
            if(!i){
                autoSpout=option(group,"启动时开启 Spout2","autoSpout",sp->auto_start);
                continuous=option(group,"隐藏时仍发送滤镜画面","continuous",sp->continuous_broadcast);
            } else if(i==1) {
                program=option(group,"节目指示灯（Tally）","tallyProgram",cfg->TallyProgramEnabled);
                program->setToolTip("向已连接的 NDI 来源指示它是否出现在节目画面中");
            } else {
                preview=option(group,"预览指示灯（Tally）","tallyPreview",cfg->TallyPreviewEnabled);
                preview->setToolTip("向已连接的 NDI 来源指示它是否出现在预览画面中");
            }
        }
        selectRoute(0);
        program->setEnabled(readyNdi());preview->setEnabled(readyNdi());
        auto *save=action("saveRoutes","保存全部设置",[this]{saveRoutes();},Button::Primary);
        save->setFixedHeight(38);l->addWidget(save);
        ndiLink=label(readyNdi()?"NDI® Runtime "+caps.ndiVersion:"NDI® Runtime 不可用","caption");
        auto *linkRow=new QWidget;auto *lt=row(linkRow,2,2);lt->addWidget(ndiLink,1);
        lt->addWidget(action("ndiSite","ndi.video",[]{QDesktopServices::openUrl(QUrl("https://ndi.video/"));},Button::Link,Glyph::Link));l->addWidget(linkRow);
        auto *trademark=label("NDI® is a registered trademark of Vizrt NDI AB.","caption");
        trademark->setWordWrap(true);l->addWidget(trademark);
        l->addStretch(1);
    }
    bool saveRoutes() {
        auto *cfg=Config::Current();auto *sp=win_spout_config::get();
        QString n[3];
        for(int i=0;i<3;++i) {
            n[i]=names[i]->text().trimmed();
            if(i&&!readyNdi())continue;
            if (n[i].isEmpty()||n[i].toUtf8().size()>127||n[i].contains(QRegularExpression(R"([\\/:*?"<>|])"))) {
                selectRoute(i);notify(routes[i]+" 的名称为空、过长或含有特殊符号",true);names[i]->setFocus();return false;
            }
        }
        if(readyNdi()&&n[1].compare(n[2],Qt::CaseInsensitive)==0){selectRoute(2);names[2]->setFocus();notify("NDI 的两个发送名称需要不同",true);return false;}
        if ((running(0)&&n[0]!=sp->spout_output_name)||
            (running(1)&&(n[1]!=cfg->OutputName||groups[0]->text()!=cfg->OutputGroups))||
            (running(2)&&(n[2]!=cfg->PreviewOutputName||groups[1]->text()!=cfg->PreviewOutputGroups))) {
            notify("请先在总览关闭要改名或更改分组的输出",true);return false;
        }
        sp->auto_start=autoSpout->isChecked();sp->continuous_broadcast=continuous->isChecked();
        sp->spout_output_name=n[0];sp->save();
        if(readyNdi()) {
            cfg->OutputName=n[1];cfg->PreviewOutputName=n[2];
            cfg->OutputGroups=groups[0]->text().trimmed();cfg->PreviewOutputGroups=groups[1]->text().trimmed();
            cfg->TallyProgramEnabled=program->isChecked();cfg->TallyPreviewEnabled=preview->isChecked();cfg->Save();
        }
        revertRoutes();
        notify("已保存发送设置");refresh(false);return true;
    }
    void addSource(int i) {
        if(!outputsReady()||(!i&&!caps.spoutVideo)||(i&&!readyNdi())){notify("来源尚未就绪",true);return;}
        obs_source_t *sceneSource=obs_frontend_get_current_scene();
        obs_scene_t *scene=sceneSource?obs_scene_from_source(sceneSource):nullptr;
        if(!scene){obs_source_release(sceneSource);notify("请先创建一个场景",true);return;}
        const QString base=i?"NDI 来源":"Spout2 来源";
        QString name=base;
        for(int n=2;;++n) {
            auto *has=obs_get_source_by_name(qPrintable(name));
            if(!has)break;
            obs_source_release(has);
            name=base+QString(" %1").arg(n);
        }
        auto *s=obs_source_create(i?"ndi_source":"spout_capture",qPrintable(name),nullptr,nullptr);
        if(s && obs_scene_add(scene,s)){
            obs_frontend_open_source_properties(s);
            notify("已添加 "+name+"，可在属性中选择发送端");
        } else notify("来源创建失败，请检查 OBS 日志",true);
        obs_source_release(s);obs_source_release(sceneSource);refresh(false);
    }
    void toggleRecording(){
        if(pendingRec||!outputsReady())return;
        auto recording=obs_frontend_recording_active();
        if(recording&&!recordConfirm){
            recordConfirm=true;confirmExpiry.start(4000);recButton->label("确认停止");return;
        }
        pendingRec=true;recordConfirm=false;recButton->setEnabled(false);
        if(recording)obs_frontend_recording_stop();else obs_frontend_recording_start();
        QTimer::singleShot(900,this,[this]{pendingRec=false;refresh(false);});
    }
    void toggleRoute(int i,bool enable){
        if(!outputsReady()||transitioning[i])return;
        if(enable&&currentProfileDirty) {
            toggles[i]->setChecked(false);go(2);notify("发送设置尚未保存，请先保存后再开启",true);return;
        }
        transitioning[i]=true;toggles[i]->setEnabled(false);
        if(!i){
            if(enable)spout_output_start(qPrintable(win_spout_config::get()->spout_output_name));
            else spout_output_stop();
        }else if(readyNdi()){
            auto c=Config::Current();
            if(i==1)c->OutputEnabled=enable;else c->PreviewOutputEnabled=enable;
            if(i==1)enable?main_output_init():main_output_stop();
            else enable?preview_output_init():preview_output_stop();
        }
        QTimer::singleShot(750,this,[this,i,enable]{
            transitioning[i]=false;
            if(outputsReady() && running(i)!=enable) {
                if(enable&&i&&readyNdi()){
                    auto c=Config::Current();
                    (i==1?c->OutputEnabled:c->PreviewOutputEnabled)=false;
                }
                notify(routes[i]+(enable?" 未能启动，请检查格式及日志":" 仍在关闭，请稍候"),true);
            }
            refresh(false);
        });
    }
    QString roomState(){
        const auto &s=live->state();
        if(s.dropped)return "推流中断";
        if(s.reconnecting)return "正在重连";
        if(s.offline)return "连接异常";
        if(s.auth==Live::Auth::Checking)return "检查登录中";
        if(s.auth!=Live::Auth::SignedIn)return "未登录";
        if(!s.roomLoaded)return "未获取房间信息";
        return s.room.live?"房间直播中":"房间未开播";
    }
    void refresh(bool sample){
        if(!outputsReady()||!isEnabled()) return;
        if(sample&& !isVisible()) return;
        const bool streaming=obs_frontend_streaming_active(),recording=obs_frontend_recording_active();
        auto *video=obs_get_video();
        if(sample) {
            obs_video_info info{};
            auto *scene=obs_frontend_get_current_scene();
            QString resolution=obs_get_video_info(&info)? QString("%1×%2").arg(info.output_width).arg(info.output_height):"—";
            monitor->sample(obs_get_active_fps(),obs_get_average_frame_time_ns()/1e6,resolution,scene?QString::fromUtf8(obs_source_get_name(scene)):"未选择场景");
            obs_source_release(scene);heading->update();
        }
        const auto &s=live->state();
        const QString push=streaming?(s.streamTargetIsBilibili?"B 站推流中":"其他推流中"):s.streamStarting?"连接中":"未推流";
        room.sub->setText(safeElide(room.sub,roomState()+" · "+push));
        accountButton->label(s.auth==Live::Auth::SignedOut?"去登录":"直播间");
        recButton->setEnabled(!pendingRec);
        if(!recording)recordConfirm=false;
        recButton->mode=recording?Button::Alert:Button::Normal;
        recButton->label(recording?(recordConfirm?"确认停止":"停止录制"):"开始录制");
        auto *r=obs_frontend_get_recording_output();
        auto *stream=obs_frontend_get_streaming_output();
        if(recording){
            const auto total=r?obs_output_get_total_frames(r):0;
            const auto rate=video?video_output_get_frame_rate(video):0;
            const int sec=rate>0?int(total/rate):0;
            const auto elapsed=QString("%1:%2:%3").arg(sec/3600,2,10,QLatin1Char('0')).arg(sec/60%60,2,10,QLatin1Char('0')).arg(sec%60,2,10,QLatin1Char('0'));
            record.sub->setText(safeElide(record.sub,(obs_frontend_recording_paused()?"暂停 ":"")+elapsed));
        } else record.sub->setText("未录制");
        const auto dropped=stream&&streaming?QString::number(obs_output_get_frames_dropped(stream)):"—";
        const auto skipped=video?QString::number(video_output_get_skipped_frames(video)):"—";
        detailText->setToolTip("渲染和编码从上次重置视频起计。网络统计仅包括本次推流。");
        detailText->setText(QString("渲染延迟  %1 帧      编码跳帧  %2 帧\n网络丢帧  %3          %4")
            .arg(obs_get_lagged_frames()).arg(skipped,dropped,push));
        details->label(detailText->isHidden()?"性能详情":"收起详情");
        obs_output_release(r);obs_output_release(stream);
        const bool ndi=readyNdi();
        auto *cfg=Config::Current(false);
        QStringList namesText{win_spout_config::get()->spout_output_name,cfg->OutputName,cfg->PreviewOutputName};
        for(int i=0;i<3;i++) {
            bool available=!i||ndi;
            bool on=available&&running(i);
            if(!transitioning[i])toggles[i]->setChecked(on);
            toggles[i]->setEnabled(available&&!transitioning[i]);
            const auto hint=available?(on?"发送中 · "+namesText[i]:hints[i]):"需要 NDI Runtime 6.3+";
            status[i]->setText(safeElide(status[i],hint));
            const auto color="color:"+(on?ink.ok:ink.dim).name()+";";
            if (status[i]->styleSheet()!=color)status[i]->setStyleSheet(color);
        }
        if((sample&&(diskTicks++%5==0))||recordPath.isEmpty()){
            auto path=owned(obs_frontend_get_current_record_output_path());
            if(!path.isEmpty() && !path.startsWith("//") && !path.startsWith("\\\\")) {
                QFileInfo fi(path);
                recordPath=fi.isDir()?fi.absoluteFilePath():fi.absolutePath();
            }else recordPath.clear();
            QStorageInfo drive(recordPath);
            bool ok=!recordPath.isEmpty()&&drive.isValid()&&drive.isReady()&&drive.bytesAvailable()>=0;
            disk->setText(ok?QString("可用空间  %1 GiB").arg(drive.bytesAvailable()/1073741824.,0,'f',1):"可用空间  —");
            recordFolder->setEnabled(!recordPath.isEmpty());recordFolder->setToolTip(recordPath);
            profile->setText("当前配置  ·  "+owned(obs_frontend_get_current_profile()));
        }
        if(pages->currentIndex()==2){
                int counts[2]{};
                obs_enum_sources([](void *data,obs_source_t *o){
                    auto *n=static_cast<int*>(data);const char *key=obs_source_get_unversioned_id(o);
                    if(key&&!strcmp(key,"spout_capture")) n[0]++;
                    if(key&&!strcmp(key,"ndi_source")) n[1]++;
                    return true;
                },counts);
                sources->setText(QString("场景集合内    Spout2  %1    /    NDI  %2").arg(counts[0]).arg(counts[1]));
        }
    }
    void appearance(bool night) {
        dark=night;ink.select(night);
        setProperty("night",night);
        themeButton->glyph=night?Glyph::Sun:Glyph::Moon;
        themeButton->setAccessibleName(night?"切换浅色":"切换深色");
        themeButton->setToolTip(themeButton->accessibleName());themeButton->update();
        QString css=R"(
            QWidget#studioPanel, QWidget#body, QWidget#well, QScrollArea#scroll { background: $bg; border: none; }
            QWidget#body QSlider[chatSlider="true"] { background: transparent; min-height: 24px; }
            QWidget#body QSlider[chatSlider="true"]::groove:horizontal { height: 5px; background: $line; border-radius: 2px; }
            QWidget#body QSlider[chatSlider="true"]::sub-page:horizontal { background: #e3bf00; border-radius: 2px; }
            QWidget#body QSlider[chatSlider="true"]::handle:horizontal { width: 15px; margin: -6px 0; border-radius: 8px; background: $paper; border: 1px solid $dim; }
            QWidget#body QSlider[chatSlider="true"]::handle:horizontal:focus { border-color: $focus; }
            QWidget#body QLabel#chatStatus { font-size: 11px; color:$dim; }
            QWidget#body QLabel#chatStatus[onAir="true"] { color: $ok; }
            QFrame#studioHeader { background: #14171a; border: none; border-radius: 0; }
            QFrame#choiceRail { background: $line; border: none; border-radius: 9px; }
            QFrame#studioRail { background: #2a2e33; border: none; border-radius: 10px; }
            QFrame#tile { background: $paper; border: 1px solid $line; border-radius: 12px; }
            QWidget#rule { background: $line; }
            QWidget#body QLabel { font: 13px "Microsoft YaHei UI"; padding: 0; margin:0; background: transparent; color:$fg; border:none; }
            QWidget#body QLabel#key { font-weight: 600; }
            QWidget#body QLabel#big { font-size: 18px; font-weight: 700; }
            QWidget#body QLabel#caption { font-size: 11px; color:$dim; }
            QWidget#body QLabel#bodyText { font-size: 13px; color:$dim; }
            QWidget#body QLabel#details { color:$fg; font-size:12px; padding:10px; border-radius:10px; background:$paper; }
            QWidget#body QLineEdit[studioEntry="true"] { background:$field; border:1px solid $line; padding:0 9px; font:13px "Microsoft YaHei UI";color:$fg;border-radius:7px;selection-background-color:#fee14a;selection-color:#17191e; }
            QWidget#body QLineEdit[studioEntry="true"]:focus { border:1px solid $focus; }
            QWidget#body QLineEdit:disabled { color:$dim; }
            QScrollArea#scroll QScrollBar:vertical { width:7px; margin:3px 1px; background:transparent; }
            QScrollArea#scroll QScrollBar::handle:vertical { background:$line; min-height:38px; border-radius:2px; }
            QScrollArea#scroll QScrollBar::add-line:vertical,QScrollArea#scroll QScrollBar::sub-line:vertical { height:0; }
            QScrollArea#scroll QScrollBar::add-page:vertical,QScrollArea#scroll QScrollBar::sub-page:vertical { background:transparent; }
        )";
        css.replace("$ok",ink.ok.name()).replace("$bg",ink.bg.name()).replace("$line",ink.border.name()).replace("$paper",ink.paper.name())
           .replace("$field",ink.field.name()).replace("$dim",ink.dim.name()).replace("$fg",ink.fg.name()).replace("$focus",ink.focus.name());
        setStyleSheet(css);
        auto *inner=bili->widget(1);
        inner->setProperty("studioDark",night);
        QEvent themeEvent(QEvent::ThemeChange);
        QCoreApplication::sendEvent(inner,&themeEvent);
        for (auto *w:findChildren<QWidget*>())w->update();
    }
public:
    Panel(Live *ctrl,const Capabilities &available):live(ctrl),caps(available) {
        setObjectName("studioPanel");setMinimumWidth(282);setAttribute(Qt::WA_StyledBackground);
        auto *l=column(this);
        auto *bar=new QFrame;bar->setObjectName("studioHeader");
        auto *top=column(bar);top->setContentsMargins(12,0,12,10);top->setSpacing(2);
        auto *strip=new QWidget;auto *stripLayout=row(strip,0,7);
        stripLayout->addWidget(heading=new Heading,1);
        themeButton=action("theme","",[this]{
            appearance(!dark);auto *store=obs_frontend_get_user_config();
            config_set_bool(store,"RimliyaStudio","Dark",dark);config_save(store);refresh(false);
        },Button::Top,Glyph::Moon,28);
        stripLayout->addWidget(themeButton);top->addWidget(strip);
        auto *rail=new QFrame;rail->setObjectName("studioRail");auto *rr=row(rail,0,3);rr->setContentsMargins(3,3,3,3);
        auto *group=new QButtonGroup(this);
        const QStringList tabTitles{"总览","B 站","信号","弹幕"};
        const Glyph glyphs[]{Glyph::Stats,Glyph::Tv,Glyph::Flip,Glyph::Chat};
        for(int i=0;i<4;i++){
            auto *b=tabs[i]=action(QString("tab%1").arg(i),tabTitles[i],[this,i]{go(i);},Button::Tab,glyphs[i]);
            group->addButton(b,i);b->setCheckable(true);rr->addWidget(b,1);
        }
        tabs[0]->setChecked(true);
        top->addWidget(rail);l->addWidget(bar);
        notice=label("","notice");notice->setWordWrap(true);notice->hide();l->addWidget(notice);
        fade.setSingleShot(true);connect(&fade,&QTimer::timeout,notice,&QWidget::hide);
        pages=new Stack;l->addWidget(pages,1);
        createOverview();createLive();createSignals();createChatPage(page(pages),live);
        auto *u=obs_frontend_get_user_config();
        appearance(u&&config_get_bool(u,"RimliyaStudio","Dark"));
        connect(&clock,&QTimer::timeout,this,[this]{refresh(true);});
        clock.setTimerType(Qt::CoarseTimer);clock.start(1000);
        confirmExpiry.setSingleShot(true);
        connect(&confirmExpiry,&QTimer::timeout,this,[this]{recordConfirm=false;refresh(false);});
    }
    void showEvent(QShowEvent *event) override{
        QWidget::showEvent(event);monitor->history.clear();diskTicks=0;
        QTimer::singleShot(0,this,[this]{refresh(true);});
    }
    QSize sizeHint()const override{return {358,696};}
};
}
QWidget *createPanel(kaibo::LiveController *ctrl,const Capabilities &caps) {return new studio::Panel(ctrl,caps);}
