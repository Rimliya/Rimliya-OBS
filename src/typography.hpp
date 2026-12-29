// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <algorithm>

namespace studio {
inline QFont fontAt(int px,int weight=450,bool mono=false) {
    QFont f;
    f.setFamilies(mono ? QStringList{"Cascadia Mono","Consolas","Microsoft YaHei UI"} :
                          QStringList{"Segoe UI Variable Text","Segoe UI","Microsoft YaHei UI","Microsoft YaHei"});
    f.setPixelSize(px);
    f.setWeight(QFont::Weight(weight));
    return f;
}

inline QFont smoothFont(QFont f) {
    f.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}
inline QFont panelFont(int px,int weight=450,bool mono=false) {
    return smoothFont(fontAt(px,weight,mono));
}

// Account for overhangs in a substituted face, not just its pen advance.
inline qreal textSpan(const QFontMetricsF &metrics,const QString &s) {
    const QRectF bounds=metrics.boundingRect(s);
    return qCeil(std::max(metrics.horizontalAdvance(s),bounds.right())-std::min(0.,bounds.left()))+1;
}

// On Windows, opaque RGB targets can still get LCD subpixel colors even with
// NoSubpixelAntialias. A transparent native-resolution target uses grayscale
// coverage. Do not rescale the result or change the OBS application font.
inline void panelText(QPainter &p,QRectF rect,const QString &value,const QFont &font,
                      QColor color,Qt::Alignment align=Qt::AlignVCenter|Qt::AlignLeft,bool wrap=false) {
    if(rect.isEmpty() || value.isEmpty())return;
    const int flags=int(align) | (wrap?Qt::TextWordWrap:Qt::TextSingleLine);
    const QString text=wrap?value:QFontMetricsF(font,p.device()).elidedText(value,Qt::ElideRight,rect.width());
    if(text.isEmpty())return;
    const qreal dpr=p.device()->devicePixelRatioF();
    const QSize size(qCeil(rect.width()*dpr),qCeil(rect.height()*dpr));
    QImage layer;
    if(qint64(size.width())*size.height()<=1024*1024)
        layer=QImage(size,QImage::Format_ARGB32_Premultiplied);
    auto draw=[&](QPainter &target,QRectF area) {
        target.setRenderHint(QPainter::TextAntialiasing);
        target.setPen(color);
        target.setFont(font);
        target.drawText(area,flags,text);
    };
    if(layer.isNull()){
        p.save();draw(p,rect);p.restore();
        return;
    }
    layer.setDevicePixelRatio(dpr);
    layer.fill(Qt::transparent);
    {
        QPainter raster(&layer);
        draw(raster,QRectF(QPointF(),rect.size()));
    }
    p.drawImage(rect.topLeft(),layer);
}
inline void type(QPainter &p,QRectF rect,const QString &value,int px,QColor color,int weight=450,
                 Qt::Alignment align=Qt::AlignVCenter|Qt::AlignLeft,bool mono=false) {
    panelText(p,rect,value,panelFont(px,weight,mono),color,align);
}
} // namespace studio
