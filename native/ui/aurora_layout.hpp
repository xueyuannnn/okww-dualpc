#pragma once
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

namespace okww::aurora {
inline QLabel *label(const QString &text, const char *style="caption", bool wrap=false) {
    auto out=new QLabel(text);
    out->setTextFormat(Qt::PlainText);
    out->setObjectName(style); out->setWordWrap(wrap);
    return out;
}
inline QVBoxLayout *box(QWidget *host,int pad=14,int gap=8) {
    auto layout=new QVBoxLayout(host); layout->setContentsMargins(pad,pad,pad,pad); layout->setSpacing(gap);
    return layout;
}
inline QHBoxLayout *row(int spacing=7) {
    auto layout=new QHBoxLayout; layout->setContentsMargins(0,0,0,0); layout->setSpacing(spacing); return layout;
}
inline QScrollArea *scroll(QWidget *child) {
    auto area=new QScrollArea; area->setWidgetResizable(true); area->setWidget(child);
    area->setFrameShape(QFrame::NoFrame); area->setMinimumSize(0,0);
    area->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored); return area;
}
} // namespace okww::aurora
