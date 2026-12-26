// SPDX-License-Identifier: GPL-2.0-only
// Custom controls are all real Qt buttons: keyboard, focus, tooltips and screen readers included.
#pragma once
#include <QAbstractButton>
#include <QPainter>
#include <QPainterPath>
#include <QDateTime>
#include <QVariantAnimation>
#include <QApplication>
#include <QStyle>
#include <QPaintEvent>
#include <QVector>
#include <cmath>
#include <algorithm>

namespace studio {
struct Ink {
    bool dark=false;
    QColor bg, paper, fg, dim, border, field, focus, ok, danger;
    QColor sun{"#ffdf35"}, coal{"#16191d"}, white{"#f8fafb"};
    void select(bool night) {
        dark=night;
        bg=night?"#15181c":"#edf0f1";
        paper=night?"#22262c":"#ffffff";
        fg=night?"#f4f6f8":"#171b21";
        dim=night?"#abb4bf":"#58636c";
        border=night?"#353b42":"#d9dfe3";
        field=night?"#323840":"#e9edf0";
        focus=night?"#ffe472":"#1468b6";
        ok=night?"#64e1b6":"#087558";
        danger=night?"#ff897e":"#be3229";
    }
};
inline Ink ink;
inline QColor alpha(QColor c, int a){ c.setAlpha(a); return c; }
inline QFont fontAt(int px,int weight=450, bool mono=false){
    QFont f;
    f.setFamilies(mono ? QStringList{"Cascadia Mono","Consolas","Microsoft YaHei UI"} :
                          QStringList{"Segoe UI Variable Text","Segoe UI","Microsoft YaHei UI","Microsoft YaHei"});
    f.setPixelSize(px); f.setWeight(QFont::Weight(weight)); return f;
}
inline void type(QPainter &p, QRectF r, QString value, int px, QColor color, int weight=450, Qt::Alignment flags=Qt::AlignVCenter|Qt::AlignLeft, bool mono=false){
    p.setFont(fontAt(px,weight,mono)); p.setPen(color);
    const auto text=QFontMetricsF(p.font()).elidedText(value,Qt::ElideRight,std::max(0.,r.width()));
    p.drawText(r,flags,text);
}
inline constexpr auto right=Qt::AlignVCenter|Qt::AlignRight;
inline void box(QPainter &p, QRectF r, QColor color, double radius=9, QColor edge=Qt::transparent){
    p.setPen(edge.alpha()?QPen(edge,1):QPen(Qt::NoPen));p.setBrush(color);
    p.drawRoundedRect(r.adjusted(.5,.5,-.5,-.5),radius,radius);
}
inline void terrain(QPainter &p, QRectF r, int opacity=30) {
    p.save();
    p.setPen(QPen(QColor(218,234,245,opacity),.8));p.setBrush(Qt::NoBrush);
    p.translate(r.right()-r.width()*.10,r.top()+r.height()*.25);
    p.rotate(-24);
    for(int i=0;i<21;i++){
        QPainterPath path;
        const double a=13+7.3*i;
        for(int j=0;j<=100;j++){
            double t=6.2831853*j/100;
            double d=a*(1+.105*sin(t*3+i*.085)+.045*cos(t*5-.24)+.03*cos(t*7+i*.1));
            QPointF pt(1.25*d*cos(t)-i*.6,.74*d*sin(t)+.09*a*cos(2*t));
            if(!j)path.moveTo(pt);else path.lineTo(pt);
        }
        p.drawPath(path);
    }
    p.restore();
}
enum class Glyph { Logo, Tv, Record, Share, Network, Preview, Mixer, Plus, Arrow, Stats, Sun, Moon, Folder, Back, Shield, Link, Info, Flip, Layers, Scan, Chat, Lock, Unlock, Close, Expand, None };
inline void icon(QPainter &p,Glyph g,QPointF center,double size,QColor c){
    p.save();p.setRenderHint(QPainter::Antialiasing);
    p.translate(center);p.scale(size/24,size/24);p.translate(-12,-12);
    p.setPen(QPen(c,1.85,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);
    auto line=[&](int a,int b,int x,int y){p.drawLine(a,b,x,y);};
    auto area=[&](int a,int b,int w,int h,double r){p.drawRoundedRect(QRectF(a,b,w,h),r,r);};
    auto dot=[&](double a,double b,double radius){p.drawEllipse(QPointF(a,b),radius,radius);};
    auto solid=[&]{p.setPen(Qt::NoPen);p.setBrush(c);};
    switch(g){
    case Glyph::Logo:
        solid();
        for (auto poly : {QPolygonF{{0,20},{8,4},{13,4},{5,20}},QPolygonF{{8,20},{16,4},{21,4},{13,20}},QPolygonF{{18,15},{24,20},{15.5,20}}}) p.drawPolygon(poly);
        break;
    case Glyph::Tv: area(2,6,20,15,4);line(7,2,11,6);line(17,2,13,6);line(8,12,8,15);line(16,12,16,15);break;
    case Glyph::Record: dot(12,12,9.2);solid();dot(12,12,4.6);break;
    case Glyph::Share: area(2,3,15,12,2);area(7,9,15,12,2);break;
    case Glyph::Network: area(9,2,6,5,1.5);area(2,16,6,5,1.5);area(16,16,6,5,1.5);line(12,7,12,11);line(5,11,19,11);line(5,11,5,16);line(19,11,19,16);break;
    case Glyph::Preview:area(2,3,20,14,3);line(12,17,12,21);line(8,21,16,21);solid();p.drawPolygon(QPolygonF{{10,6.4},{10,13.6},{15.8,10}});break;
    case Glyph::Mixer: line(3,7,6,7);dot(9,7,3);line(12,7,21,7);line(3,17,12,17);dot(15,17,3);line(18,17,21,17);break;
    case Glyph::Plus: line(12,4,12,20);line(4,12,20,12);break;
    case Glyph::Arrow:line(9,5,16,12);line(16,12,9,19);break;
    case Glyph::Back:line(15,5,8,12);line(8,12,15,19);break;
    case Glyph::Stats:line(3,13,7,13);line(7,13,10,4);line(10,4,14,20);line(14,20,17,11);line(17,11,21,11);break;
    case Glyph::Sun: dot(12,12,4);for(int i=0;i<8;i++){line(12,2,12,4);p.translate(12,12);p.rotate(45);p.translate(-12,-12);}break;
    case Glyph::Moon:{QPainterPath path;path.moveTo(20.5,14);path.cubicTo(14,25,0,17.5,4,8);path.quadTo(6,4,10,3);path.cubicTo(6,11,14,17,20.5,14);p.drawPath(path);break;}
    case Glyph::Folder: p.drawPolygon(QPolygonF{{2,5},{10,5},{12,8},{22,8},{22,20},{2,20}});line(3,11,21,11);break;
    case Glyph::Shield:p.drawPolygon(QPolygonF{{12,2},{20.5,5},{20,14},{17,18},{12,22},{7,18},{4,14},{3.5,5}});line(8,12,11,15);line(11,15,16,9);break;
    case Glyph::Link:line(6,18,18,6);line(8,6,18,6);line(18,6,18,16);break;
    case Glyph::Info: dot(12,12,9.4);line(12,11,12,16);solid();dot(12,7.3,1.2);break;
    case Glyph::Flip: line(4,8,20,8);line(16,4,20,8);line(20,16,4,16);line(4,16,8,20);break;
    case Glyph::Layers:p.drawPolygon(QPolygonF{{2,8},{12,3},{22,8},{12,13}});line(2,12,12,17);line(12,17,22,12);line(2,16,12,21);line(12,21,22,16);break;
    case Glyph::Chat:area(2,4,20,14,4);line(6,18,6,22);line(6,22,11,18);line(7,9,17,9);line(7,13,13,13);break;
    case Glyph::Close:line(5,5,19,19);line(5,19,19,5);break;
    case Glyph::Expand:area(2,3,20,17,3);line(3,8,21,8);area(12,12,7,5,1);break;
    case Glyph::Lock:case Glyph::Unlock:
        area(4,10,16,11,3);line(12,14,12,17);
        if(g==Glyph::Lock){p.drawArc(QRectF(7,2,10,12),0,180*16);line(7,8,7,10);line(17,8,17,10);}
        else {p.drawArc(QRectF(10,2,10,12),20*16,160*16);line(10,8,10,10);}break;
    case Glyph::Scan: for(int i=0;i<4;i++){line(3,8,3,3);line(3,3,8,3);p.translate(12,12);p.rotate(90);p.translate(-12,-12);}line(5,12,19,12);break;
    default:break;
    }
    p.restore();
}
class Button : public QAbstractButton {
public:
    enum Variant { Normal,Primary,Plain,Top,Alert,Tab,Link,Choice };
    Variant mode;
    Glyph glyph;
    explicit Button(QString name,QString title,Variant m=Normal,Glyph g=Glyph::None):mode(m),glyph(g) {
        setObjectName(name); setText(title); setAccessibleName(title); setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(32);setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    }
    QSize sizeHint()const override {return {text().isEmpty()?32:QFontMetrics(fontAt(13,600)).horizontalAdvance(text())+26+(glyph!=Glyph::None?22:0),height()};}
    QSize minimumSizeHint() const override {return {24,height()};}
    void label(QString name){ if(text()!=name){setText(name);setAccessibleName(name);update();} }
    void focusLine(QPainter &p) {
        if(hasFocus() && window()->isActiveWindow()) {
            p.setBrush(Qt::NoBrush);p.setPen(QPen(ink.focus,1.7));p.drawRoundedRect(rect().adjusted(1,1,-2,-2),7,7);
        }
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        QColor bg=ink.field, fg=ink.fg;
        bool active=mode==Primary||(mode==Tab&&isChecked());
        if(mode==Top||mode==Tab){fg=ink.white;bg=Qt::transparent;}
        if(mode==Plain||mode==Link) {bg=Qt::transparent;fg=ink.dim;}
        if(active){bg=ink.sun;fg=ink.coal;}
        if(mode==Choice){bg=isChecked()?ink.paper:QColor(Qt::transparent);fg=isChecked()?ink.fg:ink.dim;}
        if(mode==Alert){bg=alpha(ink.danger,27);fg=ink.danger;}
        if(isDown()||underMouse()) {
            if(bg.alpha()) bg=bg.lighter(isDown()?88:(active?112:ink.dark?122:96));
            else bg=alpha(fg,isDown()?38:21);
        }
        if(!isEnabled()) p.setOpacity(.44);
        box(p,rect(),bg,mode==Choice?6:8,mode==Choice&&isChecked()?ink.border:QColor(Qt::transparent));
        int sz=mode==Link||mode==Choice?12:13;
        int iconSize=mode==Top?18:16;
        int w=QFontMetrics(fontAt(sz,600)).horizontalAdvance(text());
        int add=glyph!=Glyph::None ? iconSize+(text().isEmpty()?0:6):0;
        int start=std::max(3,(width()-w-add)/2);
        if(glyph!=Glyph::None)studio::icon(p,glyph,{double(start)+iconSize/2.,height()/2.},iconSize,fg);
        if(!text().isEmpty()) type(p,{double(start+add),0,double(width()-start-add-1),double(height())},text(),sz,fg,600);
        focusLine(p);
    }
};
class Toggle : public Button {
    QVariantAnimation motion;
    double position=0;
public:
    Toggle(const QString &name,const QString &accessible):Button(name,"") {
        setAccessibleName(accessible);setToolTip(accessible);
        setCheckable(true);setFixedSize(46,32);
        motion.setDuration(145);motion.setEasingCurve(QEasingCurve::OutCubic);
        connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){position=v.toDouble();update();});
        connect(this,&QAbstractButton::toggled,this,[this](bool on){
            motion.stop();
            if(!isVisible()||!QApplication::isEffectEnabled(Qt::UI_AnimateCombo)){position=on?1:0;update();return;}
            motion.setStartValue(position);motion.setEndValue(on?1.:0.);motion.start();
        });
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.4);
        QColor track=isChecked()?ink.sun:ink.dark?QColor("#515861"):QColor("#c5cdd2");
        if(underMouse())track=track.darker(107);
        box(p,{2,4,42,24},track,12);
        p.setPen(Qt::NoPen);p.setBrush(isChecked()?ink.coal:Qt::white);
        p.drawEllipse(QPointF(14+18*position,16),isDown()?10:9.,9.);
        focusLine(p);
    }
};
class Emblem : public QWidget {
    Glyph g;
    QColor c;
public:
    explicit Emblem(Glyph gl,QColor tint=Qt::transparent):g(gl),c(tint){setFixedSize(34,34);}
    void paintEvent(QPaintEvent*)override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        box(p,rect(),c.alpha()?alpha(c,23):ink.field,10);
        studio::icon(p,g,{17,17},20,c.alpha()?c:ink.fg);
    }
};
class Section : public QWidget {
    QString title, small;
public:
    Section(QString name,QString caption):title(name),small(caption){setFixedHeight(29);}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(2,8,4,14,ink.sun);
        int titleW=QFontMetrics(fontAt(14,700)).horizontalAdvance(title);
        type(p,{13,0,double(titleW+5),29},title,14,ink.fg,700);
        type(p,{double(22+titleW),1,double(width()-22-titleW),29},small,10,ink.dim,600,Qt::AlignVCenter|Qt::AlignLeft,true);
    }
};
class Monitor final : public Button {
public:
    double fps=0,timeMs=0;
    QString resolution="—", scene;
    QVector<double> history;
    Monitor():Button("diagnostics","",Plain){
        setFixedHeight(146);setAccessibleName("查看渲染、编码和网络详情");setToolTip("查看性能详情");
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    }
    void sample(double frames,double ms,const QString &res,const QString &name){
        fps=frames;timeMs=ms;resolution=res;scene=name;history.push_back(ms);
        if(history.size()>46)history.removeFirst();
        update();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        double w=width(),h=height();
        QPainterPath clip;clip.addRoundedRect(rect(),13,13);p.setClipPath(clip);
        QLinearGradient wash(0,0,w,h);
        wash.setColorAt(0,QColor("#151a20"));wash.setColorAt(1,QColor(underMouse()?"#394449":"#303a41"));
        p.fillRect(rect(),wash);
        terrain(p,rect(),23);
        studio::icon(p,Glyph::Layers,{24,22},16,ink.sun);
        type(p,{38,9,w-154,25},scene,13,ink.white,600);
        type(p,{w-116,10,84,24},resolution,11,QColor("#d8e2e8"),500,right,true);
        studio::icon(p,Glyph::Arrow,{w-18,22},13,QColor("#d8e2e8"));
        QString n=fps>0?QString::number(fps,'f',1):"—";
        int sz=width()<290?(fps>=100?27:32):37;
        int nw=QFontMetrics(fontAt(sz,700)).horizontalAdvance(n);
        type(p,{15,31,double(nw+6),48},n,sz,ink.white,700);
        type(p,{21.+nw,43,40,32},"FPS",13,ink.sun,700,Qt::AlignVCenter|Qt::AlignLeft,true);
        type(p,{w-129,45,113,27},QString("%1 ms").arg(timeMs,0,'f',2),17,ink.white,600,right,true);
        QRectF plot(16,84,w-32,30);
        p.setPen(QPen(QColor(255,255,255,31),1,Qt::DotLine));
        for(int y:{84,99,114}) p.drawLine(QPointF(16,y),QPointF(w-16,y));
        if(!history.empty()) {
            const double maximum=std::max(1.,*std::max_element(history.begin(),history.end())*1.2);
            QPainterPath path;QPointF first,last;
            for(int i=0;i<history.size();++i) {
                QPointF pt(plot.right()-(history.size()-1-i)*plot.width()/std::max(6.,double(history.size()-1)),plot.bottom()-plot.height()*std::clamp(history[i]/maximum,0.,1.));
                if(!i) {path.moveTo(pt);first=pt;}else path.lineTo(pt);
                last=pt;
            }
            p.setPen(QPen(ink.sun,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);p.drawPath(path);
            path.lineTo(last.x(),plot.bottom());path.lineTo(first.x(),plot.bottom());path.closeSubpath();
            QLinearGradient grad(0,84,0,115);grad.setColorAt(0,alpha(ink.sun,88));grad.setColorAt(1,alpha(ink.sun,2));p.fillPath(path,grad);
            p.setPen(Qt::NoPen);p.setBrush(ink.sun);p.drawEllipse(last,2.7,2.7);
        }
        type(p,{16,118,w-114,21},"平均渲染耗时",11,QColor("#cad3d8"),500);
        type(p,{w-104,118,88,21},QString("最近 %1 秒").arg(std::max(1,int(history.size())-1)),11,QColor("#cad3d8"),500,right);
        focusLine(p);
    }
};
} // namespace studio

