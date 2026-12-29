// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "controls.hpp"

namespace studio {
class Heading final : public QWidget {
public:
    struct Parts {
        QRectF brand, suffix, clock;
    };
    Heading() {
        setObjectName("studioHeading");
        setAccessibleName("Rimliya Studio");
        setFixedHeight(42);
    }

    static Parts measure(qreal available,const QFontMetricsF &brand,const QFontMetricsF &suffix,
                         const QFontMetricsF &clock) {
        constexpr qreal left=35, gap=6, timeGap=14;
        Parts parts;
        const auto w=textSpan(brand,"RIMLIYA");
        parts.brand={left,0,std::clamp(available-left,0.,w),40};
        const auto tagWidth=textSpan(suffix,"STUDIO");
        const auto tagX=left+w+gap;
        if(tagX+tagWidth>available)return parts;
        parts.suffix={tagX,2,tagWidth,40};

        // A proportional fallback must not make the clock come and go every second.
        qreal digit=0;
        for(int i=0;i<=9;++i)digit=std::max(digit,clock.horizontalAdvance(QChar('0'+i)));
        const qreal timeWidth=qCeil(6*digit+2*clock.horizontalAdvance(QChar(':')))+3;
        if(available-parts.suffix.right()>=timeGap+timeWidth)
            parts.clock={available-timeWidth,1,timeWidth,40};
        return parts;
    }

    static void draw(QPainter &p,qreal width,const QFont &brand,const QString &time) {
        icon(p,Glyph::Logo,{14,21},26,ink.sun);
        const auto suffix=panelFont(11,600,true),clock=panelFont(12,500,true);
        const auto parts=measure(width,QFontMetricsF(brand,p.device()),QFontMetricsF(suffix,p.device()),
                                 QFontMetricsF(clock,p.device()));
        panelText(p,parts.brand,"RIMLIYA",brand,ink.white);
        panelText(p,parts.suffix,"STUDIO",suffix,QColor("#aab4bc"));
        if(!parts.clock.isEmpty())
            panelText(p,parts.clock,time,clock,ink.white,right);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        // OBS themes can override QWidget::font(). Resolve the wordmark and
        // measure that same face on the current screen for every paint.
        draw(p,width(),panelFont(17,800),QTime::currentTime().toString("HH:mm:ss"));
    }
};
} // namespace studio
