// SPDX-License-Identifier: GPL-2.0-only
// Actual Qt widgets. No OBS process, network, desktop input, or real profile.
#include "app/controller.hpp"
#include "../src/chat-ui.hpp"
#include "chat-feed.hpp"
#include "heading.hpp"
#include "widgets.hpp"
#include "ui/area_picker.hpp"
#include "ui/theme.hpp"
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QTemporaryDir>
#include <cstdio>

static QDir output, assets, config;
static QHash<QByteArray,QByteArray> strings;
static int failures=0;
static void check(bool ok, const char *message){
    if(!ok)++failures;
    std::printf("%s %s\n",ok?"PASS":"FAIL",message);
    std::fflush(stdout);
}
extern "C" void obs_log(int, const char *format, ...){qFatal("Theme load failed: %s",format);}
const char *obs_module_text(const char *key){
    auto it=strings.constFind(key);
    return it==strings.cend()?key:it->constData();
}
char *obs_module_config_path(const char *key){return _strdup(config.filePath(key).toUtf8().constData());}
char *obs_module_file(const char *key){return _strdup(assets.filePath(key).toUtf8().constData());}
void studio::chat::subscribe(qint64,const Client &){qFatal("UI tests may not subscribe");}
static void settle(){QApplication::processEvents();QApplication::processEvents();}
static void shot(QWidget *w,const QString &name){
    settle();
    check(w->grab().save(output.filePath(name+".png")),qPrintable(name));
}

// Look at actual pixels on an opaque surface like an OBS dock. Both the
// foreground and background in these crops have a channel spread <= 21.
static bool smoothInk(const QImage &image,QRectF rect,bool dark) {
    const auto dpr=image.devicePixelRatio();
    const QRect bounds=QRectF(rect.topLeft()*dpr,rect.size()*dpr).toRect().intersected(image.rect());
    int solid=0,edge=0;
    for(int y=bounds.top();y<=bounds.bottom();++y)for(int x=bounds.left();x<=bounds.right();++x) {
        const auto c=image.pixelColor(x,y);
        if(std::max({c.red(),c.green(),c.blue()})-std::min({c.red(),c.green(),c.blue()})>26)return false;
        solid+=dark?c.green()>160:c.green()<125;
        edge+=c.green()>=130&&c.green()<=155;
    }
    return solid>=5&&edge>=2;
}

static void typography() {
    using namespace studio;
    ink.select(false);
    const auto scale=qApp->primaryScreen()->devicePixelRatio();
    const auto normal=panelFont(17,800);
    auto wide=normal;
    wide.setLetterSpacing(QFont::AbsoluteSpacing,4.5);
    auto substitute=normal;
    substitute.setFamilies({"Microsoft YaHei UI","Segoe UI"});
    auto mono=normal;
    mono.setFamilies({"Cascadia Mono","Consolas"});
    const QFontMetricsF suffix(panelFont(11,600,true)),clock(panelFont(12,500,true));
    const auto parts=[&](int width,const QFont &face){
        return Heading::measure(width,QFontMetricsF(face),suffix,clock);
    };
    check(QFontMetricsF(wide).horizontalAdvance("RIMLIYA")>111-35,
          "wide font reproduces the old fixed-position collision");
    check(parts(299,wide).suffix.x()>parts(299,normal).suffix.x()+18,"suffix follows measured brand");
    check(!parts(299,normal).clock.isEmpty()&&parts(223,wide).clock.isEmpty()&&
          !parts(223,wide).suffix.isEmpty(),"narrow dock drops the clock before the wordmark");
    check(parts(123,wide).suffix.isEmpty()&&parts(123,wide).clock.isEmpty(),"no partial suffix in extreme widths");
    bool fits=true;
    for(const auto &face:{normal,wide,substitute,mono})for(int w=35;w<=520;++w) {
        const auto [a,b,c]=parts(w,face);
        fits&=a.left()>=27&&a.right()<=w;
        if(!b.isEmpty())fits&=b.left()>=a.right()+6&&b.right()<=w&&b.width()>=suffix.horizontalAdvance("STUDIO");
        if(!c.isEmpty())fits&=!b.isEmpty()&&c.left()>=b.right()+14&&c.right()<=w&&c.width()>=clock.horizontalAdvance("23:59:59");
    }
    check(fits,"four font variants keep separate bounds across 486 heading widths");
    for(const int width:{223,299}) {
        QImage image(qCeil(width*scale),qCeil(42*scale),QImage::Format_RGB32);
        image.setDevicePixelRatio(scale);image.fill(QColor("#14171a"));
        QPainter p(&image);
        Heading::draw(p,width,wide,"23:59:59");p.end();
        const auto [a,b,c]=parts(width,wide);
        bool clear=true;
        for(int x=qCeil(a.right()*scale)+1;x<qFloor(b.left()*scale)-1;++x)
            for(int y=0;y<image.height();++y)clear&=image.pixelColor(x,y)==QColor("#14171a");
        check(clear&&smoothInk(image,a,true)&&smoothInk(image,b,true)&&(c.isEmpty()||smoothInk(image,c,true)),
              qPrintable(QString("painted header keeps clear gaps at %1 px").arg(width)));
        image.save(output.filePath(QString("heading-wide-%1.png").arg(width)));
    }
    QWidget host;
    host.setAttribute(Qt::WA_DontShowOnScreen);
    host.resize(300,80);
    auto *title=new Section("直播与录制","CONTROL");
    title->setParent(&host);title->setGeometry(0,0,290,29);
    auto *action=new Button("record","开始录制");
    action->setParent(&host);action->setGeometry(214,33,84,32);action->setFocusPolicy(Qt::NoFocus);
    auto *status=label("NDI 主画面 · 局域网","caption");
    status->setParent(&host);status->setGeometry(14,33,182,32);
    status->setFont(panelFont(13,600));
    for(bool dark:{false,true}) {
        ink.select(dark);
        host.setStyleSheet("QWidget{background:"+ink.paper.name()+";color:"+ink.fg.name()+";padding:0;border:none;}");
        host.show();settle();
        QImage image(qCeil(300*scale),qCeil(80*scale),QImage::Format_RGB32);
        image.setDevicePixelRatio(scale);image.fill(ink.paper);host.render(&image);
        check(smoothInk(image,{12,0,172,29},dark),"section has neutral antialiased edges");
        check(smoothInk(image,{15,34,170,28},dark),"mixed CJK and Latin label has neutral antialiased edges");
        check(smoothInk(image,{220,35,72,28},dark),"button has neutral antialiased edges");
        image.save(output.filePath(dark?"text-night.png":"text-day.png"));
    }
    const auto full=status->text();
    auto before=status->grab().toImage();
    status->resize(46,32);settle();
    const bool clipped=status->text()==full&&status->grab().width()<before.width();
    status->resize(182,32);settle();
    check(clipped&&status->grab().toImage()==before,"label restores all glyphs after shrinking and widening");
    ink.select(false);
}
static void mouse(QWidget *w,QEvent::Type type,QPoint global,Qt::MouseButtons buttons){
    QMouseEvent event(type,w->mapFromGlobal(global),global,
        type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,buttons,Qt::NoModifier);
    QApplication::sendEvent(w,&event);
}
static void drag(QWidget *w,QPoint from,QPoint by){
    const QPoint start=w->mapToGlobal(from);
    mouse(w,QEvent::MouseMove,start,Qt::NoButton);
    mouse(w,QEvent::MouseButtonPress,start,Qt::LeftButton);
    mouse(w,QEvent::MouseMove,start+by,Qt::LeftButton);
    mouse(w,QEvent::MouseButtonRelease,start+by,Qt::NoButton);
    settle();
}
static void key(QWidget *w,Qt::Key code){
    QKeyEvent e(QEvent::KeyPress,code,Qt::NoModifier);
    QApplication::sendEvent(w,&e);settle();
}
static bool readable(QListWidget *list,int i,bool dark){
    const QRect row=list->visualItemRect(list->item(i));
    if(!list->viewport()->rect().contains(row.center()))return false;
    const auto vp=list->viewport()->grab();
    const auto r=row.adjusted(8,5,-35,-5);
    const qreal dpr=vp.devicePixelRatio();
    const auto image=vp.toImage().copy(QRectF(r.x()*dpr,r.y()*dpr,r.width()*dpr,r.height()*dpr).toRect());
    int ink=0;
    for(int y=0;y<image.height();++y)
        for(int x=0;x<image.width();++x){
            const int lightness=image.pixelColor(x,y).lightness();
            ink+=dark?lightness>168:lightness<140;
        }
    return ink>12;
}
static void areas(){
    using namespace kaibo;
    using namespace kaibo::ui;
    std::vector<AreaGroup> groups{{1,"手游",{}},{2,"单机游戏",{}},{3,"网游",{}}};
    const char *names[]={"原神","崩坏：星穹铁道","绝区零","明日方舟","游戏之星","白银之城",
        "限定活动","明日方舟：终末地","鸣潮","王者荣耀","和平精英","第五人格"};
    int id=0;
    for(auto name:names){++id;groups[0].areas.push_back({id,name,1,"手游",id==7});}
    for(int i=0;i<250;++i)
        groups[1+i%2].areas.push_back({++id,"分区 "+std::to_string(i+1),2+i%2,groups[1+i%2].name,false});
    const std::vector<int> recent{6,3,4,5,1,8};
    const QRect screen=QGuiApplication::primaryScreen()->availableGeometry();
    QWidget anchor(nullptr,Qt::FramelessWindowHint);
    anchor.setObjectName("KaiboDock");
    anchor.setAttribute(Qt::WA_DontShowOnScreen);
    anchor.setGeometry(screen.right()-330,screen.bottom()-59,316,36);anchor.show();
    AreaPicker picker(&anchor);
    picker.setAttribute(Qt::WA_DontShowOnScreen);
    auto *list=picker.findChild<QListWidget*>();
    auto *search=picker.findChild<QLineEdit*>();
    int picked=-1;
    QObject::connect(&picker,&AreaPicker::picked,[&](int n){picked=n;});
    for(bool dark:{false,true}){
        Theme::instance().followPalette(QPalette(QColor(dark?"#15181c":"#edf0f1")));
        anchor.setStyleSheet(Theme::instance().styleSheet());
        picker.open(&anchor,groups,recent,6,false);settle();
        check(screen.contains(picker.frameGeometry()) && picker.geometry().bottom()<anchor.y(),"opens above fully inside work area");
        check(list->count()==265&&list->currentRow()==6,"long list keeps active area");
        const auto rect=list->visualItemRect(list->item(5));
        auto *vp=list->viewport();
        mouse(vp,QEvent::MouseMove,vp->mapToGlobal(rect.center()),Qt::NoButton);settle();
        shot(&picker,dark?"areas-dark":"areas-light");
        const auto first=list->indexAt(QPoint(18,1));
        const QRect firstRect=list->visualRect(first);
        check(first.isValid() && firstRect.top()==0,"popup starts at a whole row");
        check(list->viewport()->height()%firstRect.height()<10,"no half row at bottom");
        check(readable(list,4,dark),"normal row has contrasting text");
        check(readable(list,5,dark),"hover row has contrasting text");
        check(readable(list,6,dark),"selected row has contrasting text");
        key(search,Qt::Key_Down);
        check(list->currentRow()==8,"arrow skips restricted area");
        search->setText("限定活动");settle();
        picked=-1;key(search,Qt::Key_Return);
        check(picker.isVisible()&&picked==-1,"enter cannot select a restricted item");
        search->setText("白银");settle();
        check(list->count()==2,"CJK search");
        key(search,Qt::Key_Return);
        check(picked==6&&!picker.isVisible(),"return selects result");
        picker.hide();
    }
    anchor.move(screen.left()-15,screen.top()+12);settle();
    picker.open(&anchor,{}, {},0,true);settle();
    check(screen.contains(picker.frameGeometry())&&picker.y()>anchor.geometry().bottom(),"opens below and clamps left edge");
    picker.updateData(groups,recent,202,false);settle();
    check(screen.contains(picker.frameGeometry())&&list->currentItem()&&
        list->viewport()->rect().contains(list->visualItemRect(list->currentItem()).center()),"asynchronous list centers selection");
    search->setText("不存在的分区");settle();
    check(!list->isVisible()&&screen.contains(picker.frameGeometry()),"empty results fit");
    key(search,Qt::Key_Escape);
    check(!picker.isVisible(),"escape cancels");
    anchor.move(screen.right()-105,screen.center().y());settle();
    picker.open(&anchor,groups,{},6,false);settle();
    check(screen.contains(picker.frameGeometry()),"right edge and short display");
    Theme::instance().followPalette(QPalette(QColor("#edf0f1")));
    picker.refreshTheme();settle();
    check(readable(list,6,false),"theme refresh while open");
    search->setText("白银");settle();
    auto *vp=list->viewport();
    const QPoint pos=list->visualItemRect(list->item(1)).center();
    picked=-1;drag(vp,pos,{0,0});
    check(!picker.isVisible()&&picked==6,"mouse chooses search result");
    picker.open(&anchor,{}, {},0,false);settle();
    bool retry=false;
    QObject::connect(&picker,&AreaPicker::retryRequested,[&]{retry=true;});
    for(auto *button:picker.findChildren<QPushButton*>())if(button->isVisible()&&button->text()=="重试")button->click();
    check(retry&&screen.contains(picker.frameGeometry()),"failed load keeps usable retry action");
    picker.hide();
}

static bool hasChatInk(const QImage &image,QColor expected,int top=12){
    const auto dpr=image.devicePixelRatio();
    int count=0;
    for(int y=qCeil(top*dpr);y<image.height()-qCeil(17*dpr);++y)
        for(int x=qCeil(12*dpr);x<image.width()-qCeil(12*dpr);++x){
            const QColor c=image.pixelColor(x,y);
            if(c.alpha()>240&&qAbs(c.red()-expected.red())<12&&qAbs(c.green()-expected.green())<12&&
               qAbs(c.blue()-expected.blue())<12&&++count>5)return true;
        }
    return false;
}
static void chat(){
    studio::ink.select(false);
    kaibo::LiveController live;
    QSize savedSize;
    int savedHeight=0;
    for(bool reload:{false,true}){
        QScrollArea host;
        host.setAttribute(Qt::WA_DontShowOnScreen);
        host.setWidgetResizable(true);host.resize(358,708);
        auto *body=new QWidget;body->setObjectName("body");
        auto *page=studio::column(body,12,8);page->setAlignment(Qt::AlignTop);
        host.setWidget(body);
        studio::createChatPage(page,&live);
        host.show();settle();
        auto press=[&](const char *id){body->findChild<QAbstractButton*>(id)->click();settle();};
        QWidget *overlay=nullptr;
        for(auto *w:QApplication::topLevelWidgets())if(w->objectName()=="floatingDanmaku")overlay=w;
        if(!overlay)qFatal("missing floating widget");
        overlay->setAttribute(Qt::WA_DontShowOnScreen);
        auto *view=body->findChild<QWidget*>("chatView");
        check(!overlay->isVisible(),"overlay starts hidden");
        press("chatDemo");press("showChat");
        if(reload){
            check(overlay->size()==savedSize,"floating size survives a new session");
            check(view->height()==savedHeight,"dock height survives a new session");
            studio::closeChatWindow(body);continue;
        }
        const int old=view->height();
        drag(view,{view->width()/2,old-5},{0,82});
        check(view->height()==old+82,"resize dock by dragging lower edge");
        shot(view,"chat-resized");
        const auto light=view->grab().toImage();
        check(hasChatInk(light,studio::ink.fg)&&hasChatInk(light,QColor("#796100")),"light chat text and nickname colors");
        studio::ink.select(true);view->update();settle();
        const auto dark=view->grab().toImage();
        check(hasChatInk(dark,studio::ink.fg)&&hasChatInk(dark,QColor("#ffe66c")),"dark palette invalidates cached rows");
        shot(view,"chat-dark");
        studio::ink.select(false);view->update();settle();
        check(view->grab().toImage()==light,"returning to light palette restores cached appearance");
        mouse(view,QEvent::MouseButtonDblClick,view->mapToGlobal(QPoint(view->width()/2,view->height()-6)),Qt::LeftButton);
        settle();
        check(view->height()==old,"double click to reset dock height");
        key(view,Qt::Key_Down);check(view->height()==old+12,"keyboard adjustment");
        key(view,Qt::Key_Home);check(view->height()==old,"keyboard reset");
        drag(view,{view->width()/2,old-5},{0,-500});
        check(view->height()==96,"dock minimum height");
        drag(view,{view->width()/2,view->height()-5},{0,384});
        savedHeight=view->height();
        check(savedHeight==480,"tall dock height");

        host.resize(295,425);settle();
        check(view->height()==savedHeight&&view->width()<=host.viewport()->width(),"dock width follows sidebar");
        overlay->setGeometry(QRect(host.screen()->availableGeometry().center()-QPoint(170,117),QSize(340,234)));
        settle();
        for(auto x:{-1,0,1})for(auto y:{-1,0,1}){
            if(!x&&!y)continue;
            const QRect before=overlay->geometry();
            const int px=x==0?before.width()/2:x<0?3:before.width()-4;
            const int py=y==0?before.height()/2:y<0?3:before.height()-4;
            drag(overlay,{px,py},{x*9,y*11});
            const QRect expected=before.adjusted(x<0?-9:0,y<0?-11:0,x>0?9:0,y>0?11:0);
            check(overlay->geometry()==expected,qPrintable(QString("resize edge/corner (%1,%2), opposite edge fixed").arg(x).arg(y)));
        }
        shot(overlay,"overlay-resized");
        const auto wide=overlay->grab().toImage();
        check(hasChatInk(wide,QColor("#ffe66c"),50)&&hasChatInk(wide,QColor("#fafbfc"),50),"overlay has outlined messages");
        check(overlay->grab().toImage()==wide,"warm overlay pixels are stable");
        const QRect full=overlay->geometry();
        drag(overlay,{4,4},{1000,1000});
        check(overlay->size()==overlay->minimumSize()&&overlay->geometry().bottomRight()==full.bottomRight(),"resize clamps without moving opposite corner");
        auto *font=body->findChild<QSlider*>("chatFont");
        font->setValue(32);settle();
        check(overlay->height()>=QFontMetrics(studio::fontAt(32,500)).height()+61,"smallest window fits one line at maximum font");
        shot(overlay,"overlay-compact");
        font->setValue(18);overlay->setGeometry(full);settle();
        check(overlay->grab().toImage()==wide,"resizing and restoring font drops compact row");
        press("chatClear");
        check(!hasChatInk(overlay->grab().toImage(),QColor("#ffe66c"),50)&&view->property("messageCount").toInt()==0,
              "clear removes cached preview");
        press("chatDemo");press("chatDemo");
        check(overlay->grab().toImage()==wide,"recreated preview has all four distinct rows");
        auto *opacity=body->findChild<QSlider*>("chatOpacity");
        opacity->setValue(0);settle();
        auto image=overlay->grab().toImage();
        check(hasChatInk(image,QColor("#fafbfc"),50)&&hasChatInk(image,QColor("#ffe66c"),50),
              "zero-opacity background retains text");
        shot(overlay,"overlay-transparent");
        check(image.pixelColor(3,image.height()/2).alpha()>0,"transparent overlay retains clickable rim");
        const QRect before=overlay->geometry();
        drag(overlay,{1,overlay->height()/2},{23,0});
        check(overlay->geometry()==before.adjusted(23,0,0,0),"resize at zero opacity");
        drag(overlay,{110,20},{11,16});
        check(overlay->pos()==before.topLeft()+QPoint(34,16),"drag title moves overlay");
        savedSize=overlay->size();
        press("lockChat");
        const QRect locked=overlay->geometry();
        drag(overlay,{2,overlay->height()/2},{-17,0});
        check(overlay->geometry()==locked && overlay->testAttribute(Qt::WA_TransparentForMouseEvents),"locked window ignores resizing");
        auto lockedImage=overlay->grab().toImage();
        check(lockedImage.pixelColor(3,lockedImage.height()/2).alpha()==0,"locked transparent rim is invisible");
        press("chatRecall");
        check(overlay->size()==savedSize&&!overlay->testAttribute(Qt::WA_TransparentForMouseEvents),"recall preserves dimensions and unlocks");
        press("showChat");press("showChat");
        check(overlay->size()==savedSize,"hide and reopen keeps dimensions");
        studio::closeChatWindow(body);
    }
}
int main(int argc,char **argv){
    QApplication app(argc,argv);
    if(argc!=2)qFatal("expected one output directory, run from project root");
    QTemporaryDir profile;
    if(!profile.isValid())qFatal("no temp profile");
    config=profile.path();
    assets=QDir("stage/plugins/rimliya-obs/data");
    output=QDir(app.arguments().at(1));
    if(!output.mkpath("."))qFatal("output directory");
    QFile file(assets.filePath("locale/zh-CN.ini"));
    if(!file.open(QIODevice::ReadOnly))qFatal("locale missing");
    for(auto row:file.readAll().split('\n')){
        row=row.trimmed();
        const auto at=row.indexOf("=\"");
        if(at>0&&row.endsWith('"'))strings.insert(row.first(at),row.mid(at+2,row.size()-at-3));
    }
    if(!kaibo::ui::Theme::instance().load())qFatal("theme");
    app.setFont(studio::fontAt(13));
    app.setStyleSheet("QListView::item { color: white; border:1px solid transparent; }"
                      "QListView::item:hover {color: white; border: 1px solid #454e60;}"
                      "QListView::item:selected {border: 1px solid #307dff;}"
                      "QScrollBar:vertical {border:1px solid #202632;}");
    const auto screen=app.primaryScreen();
    std::printf("screen %d x %d dpr %.3f\n",screen->availableSize().width(),screen->availableSize().height(),screen->devicePixelRatio());
    typography();
    areas();
    chat();
    return failures?1:0;
}
