#pragma once
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTabBar>
#include <QTextEdit>
#include <QTreeWidget>

// Only used by the isolated review route / QA tests, never to inspect a normal
// user's page. No field contents, file paths, device details or log text.
namespace okww::review {
inline QString actionId(QWidget *w){
    QString id=w->property("auditId").toString();if(!id.isEmpty())return id;
    if(w->property("topPage").isValid())return "top/"+w->property("topPage").toString();
    id=w->objectName();
    auto b=qobject_cast<QAbstractButton*>(w);
    if(!id.isEmpty()&&id!="primary"&&id!="secondary"&&id!="chip"&&id!="qt_scrollarea_viewport")return id;
    if(b&&!b->text().trimmed().isEmpty())return b->text().simplified().left(56);
    if(!w->accessibleName().isEmpty())return w->accessibleName().simplified().left(72);
    if(!w->toolTip().isEmpty())return w->toolTip().simplified().left(58);
    return QString::fromLatin1(w->metaObject()->className());
}
inline QJsonArray inventory(QWidget *root,QWidget *page,QWidget *dock){
    QJsonArray rows;
    const auto append=[&](QWidget *w,const QString &id,const QString &kind,const QString &text,QRect rect,bool enabled,QString reason={}){
        if(!rect.isValid())return;
        const auto p=w->mapTo(root,rect.center());auto recipient=root->childAt(p);
        const bool hit=recipient==w||(recipient&&w->isAncestorOf(recipient));
        const auto scope=dock&&(dock==w||dock->isAncestorOf(w))?"dock":page&&(page==w||page->isAncestorOf(w))?"page":"shell";
        if(reason.isEmpty()&&!enabled)
            for(auto current=w;current&&reason.isEmpty();current=current->parentWidget())reason=current->toolTip().simplified().left(110);
        QJsonObject row{{"scope",scope},{"id",id},{"kind",kind},{"label",text.simplified().left(74)},
                        {"enabled",enabled},{"reason",reason},{"x",p.x()},{"y",p.y()},
                        {"w",rect.width()},{"h",rect.height()},{"centerHit",hit}};
        if(auto b=qobject_cast<QAbstractButton*>(w);b&&b->isCheckable())row["checked"]=b->isChecked();
        rows.append(row);
    };
    for(auto w:root->findChildren<QWidget*>()){
        if(!w->isVisible()||w->window()!=root||w->testAttribute(Qt::WA_TransparentForMouseEvents))continue;
        const auto id=actionId(w);const bool on=w->isEnabled();
        if(id=="axisTimeline"){
            append(w,id,"canvas","在时间轴定位",w->rect(),on);
        }else if(auto t=qobject_cast<QTabBar*>(w)){
            for(int i=0;i<t->count();++i)if(t->isTabVisible(i))
                append(w,id+"/"+QString::number(i),"tab",t->tabText(i),t->tabRect(i),on&&t->isTabEnabled(i),t->tabToolTip(i));
        }else if(auto b=qobject_cast<QAbstractButton*>(w)){
            auto title=b->text();if(title.isEmpty())title=b->accessibleName();
            if(title.isEmpty())title=b->toolTip();
            append(w,id,b->isCheckable()?"toggle":"button",title,w->rect(),on);
        }else if(auto combo=qobject_cast<QComboBox*>(w)){
            append(w,id,"choice",combo->accessibleName(),w->rect(),on);
        }else if(auto s=qobject_cast<QAbstractSpinBox*>(w)){
            if(!s->isReadOnly())append(w,id,"number",s->accessibleName(),w->rect(),on);
        }else if(auto e=qobject_cast<QLineEdit*>(w)){
            if(!e->isReadOnly()&&!qobject_cast<QAbstractSpinBox*>(w->parentWidget())&&!qobject_cast<QComboBox*>(w->parentWidget()))
                append(w,id,"text",e->placeholderText(),w->rect(),on);
        }else if(auto plain=qobject_cast<QPlainTextEdit*>(w)){
            if(!plain->isReadOnly())append(w,id,"editor",w->accessibleName(),w->rect(),on);
        }else if(auto rich=qobject_cast<QTextEdit*>(w)){
            if(!rich->isReadOnly())append(w,id,"editor",w->accessibleName(),w->rect(),on);
        }else if(auto slider=qobject_cast<QAbstractSlider*>(w)){
            if(!qobject_cast<QScrollBar*>(slider))append(w,id,"slider",w->accessibleName(),w->rect(),on);
        }else if(auto view=qobject_cast<QAbstractItemView*>(w)){
            if(!view->model())continue;
            // View delegates may handle clicks without any child button.
            for(int i=0;i<view->model()->rowCount();++i){
                auto ix=view->model()->index(i,0);
                if(!ix.isValid())continue;
                const auto rect=view->visualRect(ix);
                const auto flags=view->model()->flags(ix);
                if(!rect.isValid()||!(flags&(Qt::ItemIsSelectable|Qt::ItemIsUserCheckable|Qt::ItemIsEditable)))continue;
                auto title=QString("第 %1 行").arg(i+1);
                if(id=="endgameModes"||id=="endgameTeamSlots")title=ix.data().toString();
                const auto key=id+"/"+QString::number(i);
                append(view->viewport(),key,"row",title,rect,on&&flags.testFlag(Qt::ItemIsEnabled));
                if(id!="queueItems"&&(id!="dockQueue"||view->palette().window().color().lightness()>=128))continue;
                const bool dockRow=id=="dockQueue";
                const auto status=view->model()->index(i,5);
                const auto r=dockRow?view->visualRect(status):rect;
                if(dockRow&&(!status.data().toString().contains("等待")||r.width()<=150))continue;
                for(int k=0;k<2;++k){
                    auto area=dockRow?QRect(r.right()-65+32*k,r.center().y()-12,26,24):QRect(r.right()-138+37*k,r.center().y()-14,30,28);
                    const bool can=on&&view->model()->property("reorder").toBool()&&(k?i+1<view->model()->rowCount():i>0);
                    append(view->viewport(),key+(k?"/down":"/up"),"row button",k?"下移":"上移",area,can,
                           can?QString{}:QString("到达边界，或任务正在运行、收尾"));
                }
                if(!dockRow)append(view->viewport(),key+"/enabled","row toggle","启用任务",QRect(r.right()-58,r.center().y()-12,42,24),
                    on&&flags.testFlag(Qt::ItemIsUserCheckable),flags.testFlag(Qt::ItemIsUserCheckable)?QString{}:ix.data(Qt::ToolTipRole).toString());
            }
        }
    }
    return rows;
}
} // namespace okww::review
