// SPDX-License-Identifier: GPL-2.0-only
#include "chat-ui.hpp"
#include "chat-feed.hpp"
#include "widgets.hpp"
#include "app/controller.hpp"
#include <QCloseEvent>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPointer>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QSlider>
#include <QTextLayout>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <windows.h>
#include <memory>
#include <thread>

namespace studio {
#ifdef RIM_CHAT_BENCH
void chatBenchVisible(const QString &,bool,qsizetype);
#endif
namespace {
struct ChatLog {
    QList<chat::Line> rows;
    QSet<QString> known;
    QString state="未连接";
    bool online=false, demo=false;
    static constexpr int defaultHeight=148;
    int size=18, opacity=78, viewHeight=defaultHeight;
    void clear(){known.clear();rows.clear();}
    // Separate from server keys. Previews can have empty keys and a room can
    // reuse a key after a reconnect, but cached rows must never alias.
    quint64 serial=0;
    int append(QList<chat::Line> batch){
        int accepted=0;
        for(auto &entry:batch){
            if(!entry.key.isEmpty()&&known.contains(entry.key))continue;
            if(!entry.key.isEmpty())known.insert(entry.key);
            rows.push_back(std::move(entry));++serial;++accepted;
            if(rows.size()>100)known.remove(rows.takeFirst().key);
        }
        return accepted;
    }
};

// A row is laid out only on a cache miss. Short windows still elide the
// newest message rather than showing a fragment of the previous one.
class ChatText {
    const QString author;
    QString text;
    QTextLayout layout;
    QTextCharFormat name,body;
    const qreal width;
    int arrange(){
        const int split=std::min(int(author.size()),int(text.size()));
        layout.setText(text);
        layout.setFormats({{0,split,name},{split,int(text.size())-split,body}});
        layout.beginLayout();
        int h=0;
        for(;;){
            auto line=layout.createLine();if(!line.isValid())break;
            line.setLineWidth(width);line.setPosition(QPointF(0,h));
            h+=qCeil(line.height())+2;
        }
        layout.endLayout();
        return h;
    }
public:
    int height;
    ChatText(const chat::Line &msg,const QFont &face,qreal w,QColor nickname,QColor color)
        :author(msg.user+"  "),text(author+msg.text),width(w){
        layout.setFont(face);layout.setCacheEnabled(true);
        QTextOption opt;opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(opt);
        name.setForeground(nickname);name.setFontWeight(650);body.setForeground(color);
        height=arrange();
    }
    void elide(qreal available,int fontSize){
        int last=0;
        for(int n=1;n<layout.lineCount();++n){
            const auto line=layout.lineAt(n);
            if(line.y()+line.height()+2>available)break;
            last=line.textStart();
        }
        const auto tail=QFontMetricsF(fontAt(fontSize,650)).elidedText(text.mid(last),Qt::ElideRight,width-2);
        text=text.left(last)+tail;
        height=arrange();
    }
    void draw(QPainter &target,QPointF at,bool outlined,const QImage *tile=nullptr)const{
        if(outlined){
            QTextCharFormat shade;shade.setForeground(QColor(7,10,15,200));
            const QList<QTextLayout::FormatRange> format{{0,int(text.size()),shade}};
            // Render the shadow once, then offset it in the original four directions.
            QImage shadow;
            if(tile){
                shadow=QImage(tile->size(),tile->format());
                if(!shadow.isNull()){
                    shadow.setDevicePixelRatio(tile->devicePixelRatio());
                    shadow.fill(Qt::transparent);
                    QPainter outline(&shadow);outline.setRenderHints(target.renderHints());
                    layout.draw(&outline,at,format);
                }
            }
            for(auto d:{QPointF(0,1.3),QPointF(.9,0),QPointF(-.9,0),QPointF(0,-.9)}){
                if(shadow.isNull())layout.draw(&target,at+d,format);
                else target.drawImage(d,shadow);
            }
        }
        layout.draw(&target,at);
    }
};

// Keep pixels for visible rows only. The title, overlay background,
// badge and controls stay live. A large window can always fall back to text.
class ChatRenderer {
    struct Tile { QImage pixels; int height=0; };
    QHash<quint64,Tile> rows;
    const bool overlay;
    QSizeF area;
    QFont font;
    QColor nameColor,textColor,paper;
    qreal scale=0;
public:
    explicit ChatRenderer(bool floating):overlay(floating){}
    void clear(){rows.clear();}
    void paint(QPainter &p,QRectF bounds,const ChatLog &log,int scroll=0){
        if(bounds.isEmpty()){clear();return;}
        p.save();p.setClipRect(bounds);
        const int sz=overlay?log.size:13;
        const auto face=fontAt(sz,500);
        const auto dpr=p.device()->devicePixelRatioF();
        const QColor nickname=overlay||ink.dark?QColor("#ffe66c"):QColor("#796100");
        const QColor color=overlay?QColor("#fafbfc"):ink.fg;
        const QColor background=overlay?QColor(Qt::transparent):ink.paper;
        if(area!=bounds.size()||font!=face||scale!=dpr||nameColor!=nickname||textColor!=color||paper!=background){
            clear();area=bounds.size();font=face;scale=dpr;nameColor=nickname;textColor=color;paper=background;
        }
        if(log.rows.isEmpty()){
            const auto c=overlay?QColor("#d8dce2"):ink.dim;
            const bool compact=bounds.height()<56;
            if(!compact)icon(p,Glyph::Chat,bounds.center()-QPointF(0,15),23,c);
            type(p,{bounds.left(),bounds.center().y()+(compact?-12:3),bounds.width(),25},
                log.online?"等待新弹幕":log.demo?"样式预览":"连接直播间后显示弹幕",12,c,500,Qt::AlignCenter);
        }
        const qsizetype budget=(overlay?8:2)*1024*1024;
        qsizetype remaining=budget;
        QHash<quint64,Tile> visible;
        const int first=int(log.rows.size())-1-scroll;
        int y=qRound(bounds.bottom());
        const qreal pad=qCeil(2*dpr)/dpr;
        for(int i=first;i>=0&&y>bounds.top();--i){
            const auto &msg=log.rows.at(i);
            const quint64 id=log.serial-quint64(log.rows.size()-1-i);
            auto tile=rows.value(id);
            if(!tile.pixels.isNull()){
                if(y-tile.height<bounds.top())break;
                y-=tile.height;
            }else{
                ChatText row(msg,font,bounds.width(),nameColor,textColor);
                const bool elided=y-row.height<bounds.top();
                if(elided){
                    if(i!=first)break;
                    row.elide(bounds.height(),sz);
                }
                y=std::max(qRound(bounds.top()),y-row.height);
                // Never reuse a truncated message after its position changes.
                const int w=qCeil((bounds.width()+2*pad)*dpr),h=qCeil((row.height+2*pad)*dpr);
                // The solid dock background preserves subpixel antialiasing.
                if(!elided&&qint64(w)*h*4<=remaining)
                    tile.pixels=QImage(w,h,overlay?QImage::Format_ARGB32_Premultiplied:QImage::Format_RGB32);
                if(tile.pixels.isNull()){
                    row.draw(p,{bounds.left(),qreal(y)},overlay);
                }else{
                    tile.height=row.height;
                    tile.pixels.setDevicePixelRatio(dpr);
                    tile.pixels.fill(paper);
                    QPainter layer(&tile.pixels);layer.setRenderHints(p.renderHints());
                    row.draw(layer,{pad,pad},overlay,&tile.pixels);
                }
            }
            if(!tile.pixels.isNull()){
                p.drawImage(QPointF(bounds.left()-pad,y-pad),tile.pixels);
                const auto bytes=tile.pixels.sizeInBytes();
                if(bytes<=remaining){
                    remaining-=bytes;
                    visible.insert(id,std::move(tile));
                }
            }
#ifdef RIM_CHAT_BENCH
            chatBenchVisible(msg.key,overlay,budget-remaining);
#endif
            y-=overlay?9:6;
        }
        rows.swap(visible);
        p.restore();
    }
};
class ChatView final:public QWidget {
    ChatLog &data;
    ChatRenderer renderer{false};
    static constexpr int grip=16;
    QRect textArea()const{return rect().adjusted(12,10,-12,-grip);}
    bool resizing=false,hover=false;
    int startY=0,startHeight=0;
    bool atGrip(QPoint pt)const{return pt.y()>=height()-grip;}
    void setViewHeight(int value){
        value=std::clamp(value,96,960);
        if(minimumHeight()==value&&maximumHeight()==value)return;
        data.viewHeight=value;setFixedHeight(value);
        if(onHeight)onHeight();
    }
    void highlight(bool on){
        if(hover==on)return;
        hover=on;
        setCursor(on?Qt::SizeVerCursor:Qt::ArrowCursor);
        update();
    }
public:
    int offset=0;
    std::function<void()> onHeight;
    explicit ChatView(ChatLog &log):data(log){
        setObjectName("chatView");setViewHeight(log.viewHeight);
        setMouseTracking(true);setFocusPolicy(Qt::StrongFocus);
        setAccessibleName("最近弹幕");
        setAccessibleDescription("拖动底边或按方向键调整高度，双击底边恢复默认高度");
        setToolTip("拖动底边调整高度，双击底边复原\n滚轮回看弹幕，双击内容返回最新");
    }
    void dropRows(){renderer.clear();}
    void hideEvent(QHideEvent *event)override{dropRows();QWidget::hideEvent(event);}
    void updateRows(){update(textArea());}
    void paintEvent(QPaintEvent *event) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(textArea().contains(event->rect()))p.fillRect(rect(),ink.paper);
        else box(p,rect(),ink.paper,12,ink.border);
        renderer.paint(p,textArea(),data,offset);
        if(offset) {
            box(p,{double(width()-84),7,76,21},ink.sun,9);
            type(p,{double(width()-84),7,76,21},"双击回到底部",10,ink.coal,600,Qt::AlignCenter);
        }
        const bool active=hover||resizing||hasFocus();
        p.setPen(QPen(active?ink.focus:alpha(ink.dim,140),active?4:3,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(width()/2.-17,height()-7.5),QPointF(width()/2.+17,height()-7.5));
    }
    void mousePressEvent(QMouseEvent *e)override{
        if(e->button()!=Qt::LeftButton||!atGrip(e->pos())){e->ignore();return;}
        resizing=true;highlight(true);startY=qRound(e->globalPosition().y());startHeight=height();
    }
    void mouseMoveEvent(QMouseEvent *e)override{
        if(resizing&&e->buttons().testFlag(Qt::LeftButton))
            setViewHeight(startHeight+qRound(e->globalPosition().y())-startY);
        else{resizing=false;highlight(atGrip(e->pos()));}
    }
    void mouseReleaseEvent(QMouseEvent *e)override{
        if(e->button()!=Qt::LeftButton)return;
        resizing=false;highlight(rect().contains(e->pos())&&atGrip(e->pos()));
        update();
    }
    void leaveEvent(QEvent*)override{if(!resizing)highlight(false);}
    void mouseDoubleClickEvent(QMouseEvent *e)override{
        if(e->button()!=Qt::LeftButton)return;
        resizing=false;
        if(atGrip(e->pos())){setViewHeight(ChatLog::defaultHeight);highlight(false);}
        else{offset=0;update();}
    }
    void keyPressEvent(QKeyEvent *e)override{
        switch(e->key()){
        case Qt::Key_Up:setViewHeight(height()-12);break;
        case Qt::Key_Down:setViewHeight(height()+12);break;
        case Qt::Key_Home:setViewHeight(ChatLog::defaultHeight);break;
        default:QWidget::keyPressEvent(e);break;
        }
    }
    void wheelEvent(QWheelEvent *e)override{
        const int d=e->angleDelta().y();
        const int next=std::clamp(offset+(d>0?1:-1),0,std::max(0,int(data.rows.size())-1));
        if(!d||next==offset){e->ignore();return;}
        offset=next;e->accept();update();
    }
};
class FloatChat final:public QWidget {
    ChatLog &data;
    ChatRenderer renderer{true};
    QPoint pressPoint;
    QRect anchor;
    static constexpr int grip=8,corner=20;
    Qt::Edges resizing;
    bool dragging=false;
    Qt::Edges hitTest(QPoint pt)const{
        const int x=pt.x(),y=pt.y();
        const bool inCorner=std::min(x,width()-1-x)<corner&&std::min(y,height()-1-y)<corner;
        const int d=inCorner?corner:grip;
        Qt::Edges result;
        if(x<d)result|=Qt::LeftEdge;
        else if(x>=width()-d)result|=Qt::RightEdge;
        if(y<d)result|=Qt::TopEdge;
        else if(y>=height()-d)result|=Qt::BottomEdge;
        return result;
    }
    void cursorFor(Qt::Edges edges){
        const bool horizontal=edges.testFlag(Qt::LeftEdge)||edges.testFlag(Qt::RightEdge);
        const bool vertical=edges.testFlag(Qt::TopEdge)||edges.testFlag(Qt::BottomEdge);
        if(horizontal&&vertical)
            setCursor(edges.testFlag(Qt::LeftEdge)==edges.testFlag(Qt::TopEdge)?Qt::SizeFDiagCursor:Qt::SizeBDiagCursor);
        else setCursor(horizontal?Qt::SizeHorCursor:vertical?Qt::SizeVerCursor:Qt::SizeAllCursor);
    }
    QRect resized(QPoint delta)const{
        QRect r=anchor;
        if(resizing.testFlag(Qt::LeftEdge))r.setLeft(std::min(anchor.left()+delta.x(),anchor.right()-minimumWidth()+1));
        if(resizing.testFlag(Qt::RightEdge))r.setRight(std::max(anchor.right()+delta.x(),anchor.left()+minimumWidth()-1));
        if(resizing.testFlag(Qt::TopEdge))r.setTop(std::min(anchor.top()+delta.y(),anchor.bottom()-minimumHeight()+1));
        if(resizing.testFlag(Qt::BottomEdge))r.setBottom(std::max(anchor.bottom()+delta.y(),anchor.top()+minimumHeight()-1));
        return r;
    }
    Button *lockBtn,*dismiss;
    static Button *topButton(QWidget *owner,QString name,QString hint,Glyph glyph){
        auto *b=new Button(name,"",Button::Top,glyph);b->setParent(owner);
        b->setToolTip(hint);b->setAccessibleName(hint);b->setFixedSize(28,28);
        b->setFocusPolicy(Qt::NoFocus);return b;
    }
public:
    bool locked=false,protection=false;
    std::function<void()> onClose,onLock,onGeometry;
    explicit FloatChat(ChatLog &log):QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus),data(log){
        setObjectName("floatingDanmaku");setWindowTitle("Rimliya · 桌面弹幕");
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_QuitOnClose,false);setMouseTracking(true);
        syncMinimum();resize(384,300);
        lockBtn=topButton(this,"floatLock","锁定并点透，在 OBS 弹幕页解锁",Glyph::Unlock);
        dismiss=topButton(this,"floatClose","隐藏悬浮窗",Glyph::Close);
        connect(lockBtn,&QAbstractButton::clicked,this,[this]{if(onLock)onLock();});
        connect(dismiss,&QAbstractButton::clicked,this,[this]{if(onClose)onClose();});
    }
    bool hasBadge()const{return locked&&!data.online&&!data.rows.empty();}
    QRect textArea()const{
        return rect().adjusted(15,locked?(hasBadge()?31:10):46,-15,locked?-10:-15);
    }
    void updateRows(){
        if(hasBadge())update();else update(textArea());
    }
    void dropRows(){renderer.clear();}
    void hideEvent(QHideEvent *event)override{dropRows();QWidget::hideEvent(event);}
    void syncMinimum(){
        setMinimumSize(184,std::max(92,QFontMetrics(fontAt(data.size,500)).height()+67));
    }
    void position(QScreen *display){
        auto r=display?display->availableGeometry():QGuiApplication::primaryScreen()->availableGeometry();
        resize(size().boundedTo(r.size()));
        move(std::max(r.left(),r.right()+1-width()-26),std::max(r.top(),std::min(r.top()+60,r.bottom()+1-height())));
    }
    void ensureVisible(){
        const QRect title(x(),y(),width(),40);
        for(auto *screen:QGuiApplication::screens()){
            auto intersection=screen->availableGeometry().intersected(title);
            if(intersection.width()>=145&&intersection.height()>=24)return;
        }
        position(QGuiApplication::primaryScreen());
    }
    void apply(bool passThrough){
        const QRect previous=geometry();
        resizing={};dragging=false;unsetCursor();
        locked=passThrough;
        setAttribute(Qt::WA_TransparentForMouseEvents,locked);
        setWindowFlag(Qt::WindowTransparentForInput,locked);
        setGeometry(previous);ensureVisible();
        lockBtn->setVisible(!locked);dismiss->setVisible(!locked);
        show();raise();
        HWND w=reinterpret_cast<HWND>(winId());
        auto style=GetWindowLongPtrW(w,GWL_EXSTYLE);
        style|=WS_EX_NOACTIVATE|WS_EX_LAYERED;
        if(locked)style|=WS_EX_TRANSPARENT;else style&=~LONG_PTR(WS_EX_TRANSPARENT);
        SetWindowLongPtrW(w,GWL_EXSTYLE,style);
        SetWindowPos(w,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE|SWP_FRAMECHANGED);
        DWORD flag=0;
        protection=SetWindowDisplayAffinity(w,WDA_EXCLUDEFROMCAPTURE)
            && GetWindowDisplayAffinity(w,&flag) && flag==WDA_EXCLUDEFROMCAPTURE;
        update();
    }
    void paintEvent(QPaintEvent *event)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const QRect area=textArea();
        const bool rowsOnly=area.contains(event->rect());
        const int opacity=qRound(data.opacity*2.55);
        // Windows forwards clicks through zero-alpha pixels on layered windows.
        // Keep the entire resize rim hittable, including the transparent corners.
        if(!locked){
            const QRect middle=rect().adjusted(grip,grip,-grip,-grip);
            QRegion rim=QRegion(rect())-QRegion(middle);
            for(int x:{0,width()-corner})for(int y:{0,height()-corner})rim+=QRect(x,y,corner,corner);
            p.save();p.setClipRegion(rim);p.fillRect(rect(),QColor(0,0,0,1));p.restore();
        }
        if(rowsOnly){
            // The text area is inside the rounded border and clear of the title.
            if(opacity>0)p.fillRect(rect(),QColor(15,18,23,opacity));
        }else if(opacity>0)box(p,rect(),QColor(15,18,23,opacity),14,QColor(219,232,243,opacity/4));
        if(!locked&&!rowsOnly) {
            QPainterPath clip;clip.addRoundedRect(rect(),14,14);
            p.save();p.setClipPath(clip);
            p.fillRect(0,0,width(),40,QColor(16,19,24,225));
            p.fillRect(0,39,width(),1,QColor(255,255,255,30));p.restore();
            icon(p,Glyph::Chat,{22,20},19,ink.sun);
            type(p,{39,0,70,40},"B 站弹幕",13,ink.white,650);
            const QColor sc=data.demo?ink.sun:data.online?QColor("#61dfb2"):QColor("#adb7c4");
            p.setPen(Qt::NoPen);p.setBrush(sc);p.drawEllipse(QPointF(111,20),3,3);
            if(width()>=230)type(p,{120,0,double(width()-193),40},data.state,11,sc,500);
            p.setPen(QPen(QColor(245,245,245,140),1.2,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(width()-15,height()-7,width()-7,height()-15);
            p.drawLine(width()-10,height()-7,width()-7,height()-10);
        }
        renderer.paint(p,area,data);
        if(hasBadge()&&!rowsOnly) {
            box(p,{9,6,100,21},ink.coal,8);
            type(p,{9,6,100,21},data.demo?"样式预览":"未连接",11,ink.sun,600,Qt::AlignCenter);
        }
    }
    void resizeEvent(QResizeEvent*)override{
        lockBtn->move(width()-67,6);dismiss->move(width()-36,6);
        if(onGeometry)onGeometry();
    }
    void moveEvent(QMoveEvent*)override{if(onGeometry)onGeometry();}
    void closeEvent(QCloseEvent *e)override{e->ignore();if(onClose)onClose();}
    void mousePressEvent(QMouseEvent *e)override{
        if(locked||e->button()!=Qt::LeftButton)return;
        pressPoint=e->globalPosition().toPoint();anchor=geometry();
        resizing=hitTest(e->pos());dragging=!resizing;
        cursorFor(resizing);
    }
    void mouseMoveEvent(QMouseEvent *e)override{
        if(locked)return;
        if(!e->buttons().testFlag(Qt::LeftButton)){dragging=false;resizing={};}
        const QPoint delta=e->globalPosition().toPoint()-pressPoint;
        if(resizing)setGeometry(resized(delta));
        else if(dragging)move(anchor.topLeft()+delta);
        else cursorFor(hitTest(e->pos()));
    }
    void mouseReleaseEvent(QMouseEvent *e)override{
        if(locked||e->button()!=Qt::LeftButton)return;
        resizing={};dragging=false;ensureVisible();
        cursorFor(hitTest(e->pos()));
    }
};

using Live=kaibo::LiveController;
class ChatSession final:public QObject {
    ChatLog data;
    Live *live;
    QSettings settings;
    std::unique_ptr<FloatChat> window;
    ChatView *view;
    QLineEdit *room;
    QLabel *status,*hint;
    Toggle *show,*lock;
    Button *connectButton,*previewButton,*own;
    QTimer save;
    bool busy=false,disconnecting=false,stopped=false,customRoom=false;
    quint64 generation=0;
    std::jthread reader;
    void remember(){
        if(window->isVisible())settings.setValue("geometry",window->saveGeometry());
        settings.setValue("viewHeight",data.viewHeight);
        settings.setValue("font",data.size);settings.setValue("opacity",data.opacity);settings.sync();
    }
    void redraw(){
        status->setText(data.state);
        status->setToolTip(data.state);
        if(status->property("onAir").toBool()!=data.online) {
            status->setProperty("onAir",data.online);status->style()->unpolish(status);status->style()->polish(status);
        }
        connectButton->label(disconnecting?"断开中":busy?"断开":"连接");
        connectButton->setEnabled(!disconnecting&&(busy||room->hasAcceptableInput()));
        connectButton->mode=busy?Button::Normal:Button::Primary;
        connectButton->update();room->setEnabled(!busy);
        own->setEnabled(!busy&&live->state().roomId>0);
        previewButton->label(data.demo?"结束预览":"样式预览");previewButton->setEnabled(!busy);
        view->setProperty("messageCount",data.rows.size());view->setProperty("online",data.online);
        view->update();window->update();
    }
    void useAccount(){
        const auto &s=live->state();
        if(!customRoom&&!busy&&!room->hasFocus())room->setText(s.auth==Live::Auth::SignedIn&&s.roomId>0?QString::number(s.roomId):"");
        redraw();
    }
    void showFloat(bool visible,bool pass){
        show->setChecked(visible);
        lock->setEnabled(visible);lock->setChecked(visible&&pass);
        if(visible){
            window->apply(pass);
            hint->setText(pass?"关闭「鼠标点透」后，可拖动边框调整大小。":
                window->protection?"拖动边框或四角调整大小。已请求排除录屏。":"拖动边框调整大小。系统未能排除录屏，请检查预览。");
        }else{
            remember();window->hide();
            hint->setText("使用显示器采集时，请先检查预览。");
        }
    }
    void clear(){
        view->offset=0;data.clear();view->dropRows();window->dropRows();redraw();
    }
    void demo(){
        if(busy)return;
        const bool enable=!data.demo;
        data.demo=enable;clear();
        if(enable) {
            data.state="样式预览";
            data.append({{"山岚","刚好赶上开播！",{}},
                         {"月光邮局","今天的画面很清晰 ✨",{}},
                         {"栗子","这个悬浮窗可以放在副屏吗？",{}},
                         {"凪","可以，拖到副屏再开启点透就好。",{}}});
        }else data.state="未连接";
        redraw();
    }
    void toggleConnection(){
        if(stopped||disconnecting)return;
        if(busy){
            reader.request_stop();disconnecting=true;data.state="正在断开";data.online=false;redraw();return;
        }
        if(!room->hasAcceptableInput())return;
        const qint64 id=room->text().toLongLong();
        busy=true;data.demo=false;data.online=false;data.state="正在连接";clear();
        const auto tag=++generation;
        reader=std::jthread([this,id,tag](std::stop_token token){
            // Queue drains on the GUI thread. Stop joins the worker before this
            // QObject dies, so queued invocations cannot reach deleted views.
            const auto post=[this,tag](auto fn){
                QMetaObject::invokeMethod(this,[this,tag,fn=std::move(fn)]()mutable{
                    if(!stopped&&tag==generation)fn();
                },Qt::QueuedConnection);
            };
            chat::subscribe(id,{
                [&]{return token.stop_requested();},
                [&](QString s,bool on){
                    post([this,s=std::move(s),on]{
                        if(disconnecting)return;
                        data.state=s;data.online=on;redraw();
                    });
                },
                [&](QList<chat::Line> list){
                    post([this,list=std::move(list)]()mutable{
                        if(disconnecting)return;
                        const auto before=data.rows.size();
                        const int accepted=data.append(std::move(list));
                        if(!accepted)return;
                        const int count=int(data.rows.size());
                        if(before!=count)view->setProperty("messageCount",count);
                        // Pin the entry being read even at the 100-row limit.
                        if(view->offset)view->offset=std::min(count-1,view->offset+accepted);
                        view->updateRows();
                        window->updateRows();
                    });
                },{},{}
            });
            post([this]{
                if(disconnecting)data.state="已断开";
                busy=false;disconnecting=false;data.online=false;redraw();
            });
        });
    }
    QSlider *slider(QWidget *box,QString key,QString name,int value,int low,int high,QString unit){
        auto *band=new QWidget;auto *l=row(band,13,9);band->setFixedHeight(38);
        auto *a=label(name);a->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);a->setFixedWidth(54);l->addWidget(a);
        auto *e=new QSlider(Qt::Horizontal);e->setObjectName(key);e->setProperty("chatSlider",true);
        e->setAccessibleName(name);e->setRange(low,high);e->setValue(value);e->setMinimumWidth(44);
        l->addWidget(e,1);
        auto *b=label(QString::number(value)+unit,"caption");b->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);b->setFixedWidth(41);b->setAlignment(Qt::AlignRight|Qt::AlignVCenter);l->addWidget(b);
        connect(e,&QSlider::valueChanged,this,[this,b,unit,key](int n){
            b->setText(QString::number(n)+unit);
            if(key=="chatFont"){data.size=n;window->syncMinimum();}else data.opacity=n;
            window->update();save.start(450);
        });
        box->layout()->addWidget(band);return e;
    }
public:
    ChatSession(QVBoxLayout *page,Live *ctrl):QObject(page->parentWidget()),live(ctrl),
        settings(owned(obs_module_config_path("danmaku.ini")),QSettings::IniFormat),window(std::make_unique<FloatChat>(data)) {
        setObjectName("studioChatService");
        data.viewHeight=std::clamp(settings.value("viewHeight",ChatLog::defaultHeight).toInt(),96,960);
        data.size=std::clamp(settings.value("font",18).toInt(),12,32);
        data.opacity=std::clamp(settings.value("opacity",78).toInt(),0,96);
        save.setSingleShot(true);connect(&save,&QTimer::timeout,this,[this]{remember();});
        window->syncMinimum();
        if(!window->restoreGeometry(settings.value("geometry").toByteArray()))
            window->position(QGuiApplication::primaryScreen());
        window->onGeometry=[this]{if(!stopped)save.start(550);};
        window->onClose=[this]{showFloat(false,false);};
        window->onLock=[this]{showFloat(true,true);};
        connect(qApp,&QGuiApplication::screenRemoved,this,[this]{if(window->isVisible())window->ensureVisible();});
        auto button=[this](QString id,QString title,Button::Variant style,auto fn,Glyph glyph=Glyph::None){
            auto *b=new Button(id,title,style,glyph);connect(b,&QAbstractButton::clicked,this,fn);return b;
        };
        own=button("ownRoom","我的房间",Button::Link,[this]{customRoom=false;room->clearFocus();useAccount();},Glyph::Tv);
        section(page,"直播弹幕","CHAT",own);
        auto *input=new QWidget;auto *line=row(input,0,8);
        room=new QLineEdit;room->setObjectName("chatRoom");room->setPlaceholderText("输入直播间号或短号");
        room->setProperty("studioEntry",true);room->setFixedHeight(35);room->setMinimumWidth(70);
        room->setAccessibleName("B 站直播间号");room->setValidator(new QRegularExpressionValidator(QRegularExpression("[1-9][0-9]{0,14}"),room));
        line->addWidget(room,1);
        connectButton=button("chatConnect","连接",Button::Primary,[this]{toggleConnection();});
        connectButton->setFixedSize(70,35);line->addWidget(connectButton);page->addWidget(input);
        auto *strip=new QWidget;auto *stripLine=row(strip,2,4);
        status=label(data.state,"caption");status->setObjectName("chatStatus");stripLine->addWidget(status,1);
        previewButton=button("chatDemo","样式预览",Button::Link,[this]{demo();});
        previewButton->setFixedWidth(65);stripLine->addWidget(previewButton);
        auto *wipe=button("chatClear","清空",Button::Link,[this]{clear();});
        wipe->setFixedWidth(34);stripLine->addWidget(wipe);page->addWidget(strip);
        view=new ChatView(data);page->addWidget(view);
        view->onHeight=[this]{if(!stopped)save.start(450);};
        section(page,"桌面悬浮窗","OVERLAY",button("chatRecall","找回窗口",Button::Link,[this]{
            window->position(view->screen());showFloat(true,false);
        },Glyph::Expand));
        auto *panel=card(page);
        show=new Toggle("showChat","显示桌面悬浮窗");
        item(panel,Glyph::Chat,"桌面显示","独立置顶 · 不添加来源").box->addWidget(show);
        lock=new Toggle("lockChat","锁定位置并允许鼠标穿透");
        item(panel,Glyph::Lock,"鼠标点透").box->addWidget(lock);lock->setEnabled(false);
        rule(panel);slider(panel,"chatFont","字号",data.size,12,32," px");
        slider(panel,"chatOpacity","不透明度",data.opacity,0,96,"%");
        hint=label("使用显示器采集时，请先检查预览。","caption");hint->setWordWrap(true);
        page->addWidget(hint);page->addStretch(1);
        connect(show,&QAbstractButton::clicked,this,[this](bool yes){showFloat(yes,false);});
        connect(lock,&QAbstractButton::clicked,this,[this](bool pass){showFloat(true,pass);});
        connect(room,&QLineEdit::textEdited,this,[this]{customRoom=true;redraw();});
        connect(room,&QLineEdit::returnPressed,this,[this]{if(!busy)toggleConnection();});
        connect(live,&Live::changed,this,[this]{useAccount();});
        useAccount();
    }
    void stop(){
        if(stopped)return;
        stopped=true;++generation;save.stop();
        if(reader.joinable())reader.request_stop();
        remember();window->hide();
        if(reader.joinable())reader.join();
    }
    ~ChatSession() override{stop();}
};
}
void createChatPage(QVBoxLayout *page,kaibo::LiveController *ctrl){new ChatSession(page,ctrl);}
void closeChatWindow(QWidget *panel){
    if(auto *s=dynamic_cast<ChatSession*>(panel->findChild<QObject*>("studioChatService")))s->stop();
}
}
