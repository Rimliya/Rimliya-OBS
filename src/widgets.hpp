// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "controls.hpp"
#include <QBoxLayout>
#include <QFrame>
#include <QLabel>
#include <obs-module.h>

namespace studio {
struct Line { QLabel *title=nullptr,*sub=nullptr; QHBoxLayout *box=nullptr; };
inline QVBoxLayout *column(QWidget *w,int m=0,int gap=0){
    auto l=new QVBoxLayout(w);l->setContentsMargins(m,m,m,m);l->setSpacing(gap);return l;
}
inline QHBoxLayout *row(QWidget *w,int m=0,int gap=0) {
    auto l=new QHBoxLayout(w);l->setContentsMargins(m,0,m,0);l->setSpacing(gap);return l;
}
// Keep QLabel's layout, accessibility and theme palette. Elide the current
// full string while painting so a resize never leaves stale, truncated text.
class PanelLabel final : public QLabel {
public:
    using QLabel::QLabel;
    void paintEvent(QPaintEvent *event) override {
        QFrame::paintEvent(event);
        QPainter painter(this);
        panelText(painter,contentsRect(),text(),smoothFont(font()),palette().color(foregroundRole()),
                  QStyle::visualAlignment(layoutDirection(),alignment()),wordWrap());
    }
};
inline QLabel *label(QString text,QString style="key"){
    auto *l=new PanelLabel(text);
    l->setFont(smoothFont(l->font()));
    l->setObjectName(style);l->setTextFormat(Qt::PlainText);
    l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    return l;
}
inline QWidget *card(QVBoxLayout *layout){
    auto *w=new QFrame;w->setObjectName("tile");
    auto *l=column(w);l->setContentsMargins(1,3,1,3);
    layout->addWidget(w);return w;
}
inline void rule(QWidget *w) {
    auto *line=new QWidget;line->setFixedHeight(1);line->setObjectName("rule");
    auto *wrap=new QWidget;auto *l=row(wrap);l->setContentsMargins(58,0,12,0);
    l->addWidget(line);w->layout()->addWidget(wrap);
}
inline Line item(QWidget *tile,Glyph glyph,QString name,QString detail={},QColor tint=Qt::transparent){
    if(tile->layout()->count())rule(tile);
    auto *w=new QWidget;auto *r=row(w,12,10);
    if(glyph!=Glyph::None)r->addWidget(new Emblem(glyph,tint));
    auto *labels=new QVBoxLayout;labels->setSpacing(1);labels->setContentsMargins(0,7,0,7);
    auto *a=label(name),*b=label(detail,"caption");b->setVisible(!detail.isEmpty());
    labels->addWidget(a);labels->addWidget(b);r->addLayout(labels,1);
    w->setMinimumHeight(detail.isEmpty()?44:57);
    w->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    tile->layout()->addWidget(w);
    return {a,b,r};
}
inline QWidget *section(QVBoxLayout *page,QString name,QString en,Button *tail=nullptr){
    auto *wrap=new QWidget;auto *r=row(wrap);
    r->addWidget(new Section(name,en),1);
    if(tail)r->addWidget(tail);
    page->addWidget(wrap);return wrap;
}
inline QString owned(char *s){QString t=QString::fromUtf8(s?s:""); bfree(s);return t;}
inline void setStatusText(QLabel *l,const QString &str) {
    l->setText(str);
    l->setToolTip(str);
}
}
