#pragma once
#include "window.hpp"
#include "nebula.hpp"
#include "aurora_layout.hpp"
#include <QDesktopServices>
#include <QPainter>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>

namespace okww::aurora {
// Compact workspaces keep primary actions visible without shrinking the text.
class ResponsiveBody final : public QWidget {
  public:
    std::function<void(bool)> adjust;
  protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        const bool compact=height()<720;
        if(adjust&&(!known_||compact!=compact_)){
            known_=true;compact_=compact;adjust(compact);
        }
    }
  private:
    bool known_=false,compact_=false;
};

// Use one display-width rule for all three dungeon lists. Their contents
// have different size hints; without this the tabs jump on each page change.
class DungeonCategories final : public QWidget {
    void fit() {
        const int next=qBound(225,qRound((window()->width()-60)*.2435),390);
        if(parentWidget()->minimumWidth()!=next || parentWidget()->maximumWidth()!=next)
            parentWidget()->setFixedWidth(next);
    }
  public:
    explicit DungeonCategories(QWidget *panel):QWidget(panel){}
  protected:
    void showEvent(QShowEvent *event) override {
        QWidget::showEvent(event);window()->installEventFilter(this);fit();
    }
    bool eventFilter(QObject *watched,QEvent *event) override {
        if(event->type()==QEvent::Resize && isVisible() && watched==window())fit();
        return QWidget::eventFilter(watched,event);
    }
};

inline QFrame *panel(QString name="classicCard") {
    auto c=new QFrame;
    c->setObjectName(name);
    c->setProperty("classicCard",true);
    return c;
}
inline QPushButton *button(QString name, QObject *context, std::function<void()> fn, QString icon={}, bool primary=false) {
    auto b=new QPushButton(name);
    if(primary) b->setProperty("primary",true);
    if(!icon.isEmpty()) classic::setFluentIcon(b,icon);
    QObject::connect(b,&QPushButton::clicked,context,std::move(fn));
    return b;
}
inline QToolButton *segment(const QString &name, QObject *context, std::function<void()> fn) {
    auto b=new QToolButton; b->setCheckable(true); b->setProperty("teamSegment",true); b->setText(name);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly); b->setAccessibleName(name);
    QObject::connect(b,&QToolButton::clicked,context,std::move(fn));
    return b;
}
inline QJsonValue value(const QJsonObject &task,const QString &key,QJsonValue fallback={}) {
    for(auto v:task.value("fields").toArray()) {
        const auto field=v.toObject(); if(field.value("key")==key)
            return field.contains("value")?field.value("value"):field.value("default");
    }
    return fallback;
}
inline QString shortName(QString text) {
    while(!text.isEmpty() && !text.front().isLetterOrNumber()) text.remove(0,1);
    return text.trimmed();
}
inline QString itemKind(const QString &id) {
    if(id=="TowerTask"||id=="WastesTask"||id=="MatrixTask") return "高难副本";
    if(id=="MergeEchoTask") return "声骸合成";
    if(id.contains("Daily")) return "日常";
    if(id.startsWith("script:")) return "脚本";
    if(id.contains("Tacet") || id.contains("FarmEcho") || id.contains("Forgery")) return "副本";
    return "内置任务";
}
inline QString targetSummary(const QString &id,const QJsonObject &cfg) {
    if(id.startsWith("Tacet")) return QString("无音区 · F2 第 %1 行").arg(cfg["Which Tacet Suppression to Farm"].toInt(1));
    if(id.startsWith("Forgery")) return QString("凝素领域 · F2 第 %1 行").arg(cfg["Which Forgery Challenge to Farm"].toInt(1));
    if(id.startsWith("FarmEcho")) {
        if(cfg["Farm Mode"]=="Cycle All Dungeons") return QString("循环 · 从第 %1 行开始").arg(cfg["Cycle Start Index"].toInt(1));
        if(cfg["Teleport to Boss"]=="Weekly Challenge") return QString("战歌重奏 · F2 第 %1 行").arg(cfg["Which Weekly Boss to Teleport"].toInt(1));
        if(cfg["Teleport to Boss"]=="Boss Challenge") return QString("讨伐强敌 · F2 第 %1 行").arg(cfg["Which Boss Challenge to Teleport"].toInt(1));
        return "当前位置";
    }
    if(id=="TowerTask") return "三塔逐层配队";
    if(id=="WastesTask") return cfg["Target Zone"]=="Regen"?"再生海域 · 上下半":"禁忌海域 · 上下半";
    if(id=="MatrixTask") return cfg["Run Stable Protocol"].toBool()?"稳态协议":"奇点扩张";
    if(id=="MergeEchoTask") return "仅游戏内已弃置声骸";
    if(id.startsWith("Daily")) return "日常与体力";
    return "已保存配置";
}
} // namespace okww::aurora
