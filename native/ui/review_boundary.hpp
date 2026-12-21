#pragma once
#include <QApplication>
#include <QClipboard>
#include <QByteArray>
#include <QVariant>

namespace okww::review {
// The isolated review command and pointer tests never start devices or games,
// check live releases, or overwrite the user's shared clipboard. The normal
// process has no such flag. Record only intent, never content or credentials.
inline bool blockedAction(const QString &type) {
    if(!qApp->property("offlineReview").toBool())return false;
    qApp->setProperty("reviewAction",type);
    return true;
}
inline void copyText(const QString &text) {
    if(blockedAction("copy")){
        qApp->setProperty("reviewCopySize",text.size());
        return;
    }
    QApplication::clipboard()->setText(text);
}
} // namespace okww::review
