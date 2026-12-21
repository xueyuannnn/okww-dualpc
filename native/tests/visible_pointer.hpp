#pragma once
#include <QtTest>
#include "action_inventory.hpp"
#include <QWindow>
#include <QPointer>
#include <QJsonDocument>
#include <QTabBar>
#include <QListWidget>
#include <QLabel>
#include <QToolButton>
#include <QComboBox>
#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QProcess>
#include <QAbstractButton>
#include <QLineEdit>
#include <QSpinBox>
#include <QInputDialog>
#include <QFileDialog>
#include <QScrollArea>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QAbstractItemView>
#include <QJsonArray>

// Exercise the real page tree by delivering a pointer to the top-level window.
// Never call a button's click() or change the selection in these interactions.
// A hit intercepted by a sibling, a disabled control, or a clipped region fails.
struct NativeClickScope {
    QVariant original=qApp->property("offlineReview");
    bool animating=QApplication::isEffectEnabled(Qt::UI_AnimateCombo);
    inline static QString scope;
    static void page(QString id){scope=id;record({{"view",id}});}
    NativeClickScope(){scope.clear();qApp->setProperty("offlineReview",true);QApplication::setEffectEnabled(Qt::UI_AnimateCombo,false);}
    ~NativeClickScope(){QApplication::setEffectEnabled(Qt::UI_AnimateCombo,animating);qApp->setProperty("offlineReview",original);}
    static void reveal(QWidget *widget){
        if(!widget)return;
        for(auto p=widget->parentWidget();p;p=p->parentWidget()){
            if(auto scroll=qobject_cast<QScrollArea*>(p))scroll->ensureWidgetVisible(widget,6,6);
        }
        flush();
    }
    static void flush(){
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr,QEvent::LayoutRequest);
        QApplication::processEvents();
    }
    static QString output(){return qEnvironmentVariable("OKWW_POINTER_TRACE");}
    static void record(QJsonObject row){
        if(output().isEmpty())return;
        row["test"]=QString::fromLatin1(QTest::currentTestFunction());
        row["platform"]=QGuiApplication::platformName();
        row["pid"]=QCoreApplication::applicationPid();
        if(!scope.isEmpty())row["scope"]=scope;
        QFile log(output()+"/events.jsonl");
        if(log.open(QIODevice::Append))log.write(QJsonDocument(row).toJson(QJsonDocument::Compact)+"\n");
    }
    static void snapshot(QWidget *window,const QString &name){
        if(output().isEmpty())return;
        flush();
        QVERIFY(window->grab().save(output()+"/"+name+".png"));
    }
    static void open(QWidget *window){
        window->setAttribute(Qt::WA_ShowWithoutActivating);
        const auto size=qEnvironmentVariable("OKWW_POINTER_SIZE","1600x900").split('x');
        window->resize(size.first().toInt(),size.last().toInt());window->show();
        QVERIFY(window->isVisible());QVERIFY(window->windowHandle());
        QTRY_VERIFY_WITH_TIMEOUT(window->windowHandle()->isExposed(),3000);
        QTest::qWait(75);
        record({{"open",true},{"exposed",window->windowHandle()->isExposed()},{"width",window->width()},{"height",window->height()}});
    }
    static bool hit(QWidget *control,QString name={},QPoint local={}){
        if(!control){record({{"name",name},{"result","missing"}});qWarning()<<"No hit target"<<name;return false;}
        QPointer<QWidget> protect(control);reveal(control);
        if(!protect){record({{"name",name},{"result","removed"}});return false;}
        auto root=control->window();
        if(local.isNull())local=control->rect().center();
        const auto pos=control->mapTo(root,local);
        auto receiver=root->childAt(pos);
        const bool reachable=receiver==control||(receiver&&control->isAncestorOf(receiver));
        if(name.isEmpty())name=control->objectName();
        if(!control->property("auditId").toString().isEmpty())name=control->property("auditId").toString();
        QJsonObject event{{"name",name},{"auditId",okww::review::actionId(control)},{"id",control->objectName()},{"x",pos.x()},{"y",pos.y()},
                        {"shown",control->isVisible()},{"enabled",control->isEnabled()},
                        {"hit",receiver?receiver->objectName():QString{}},{"reached",reachable}};
        if(!root->windowHandle()||!control->isVisible()||!control->isEnabled()||!reachable){
            event["result"]="blocked";record(event);qWarning()<<"Blocked pointer"<<event;return false;
        }
        if(auto popup=QApplication::activePopupWidget())event["popup"]=popup->metaObject()->className();
        auto b=qobject_cast<QAbstractButton *>(control);
        std::unique_ptr<QSignalSpy> spy;
        if(b)spy=std::make_unique<QSignalSpy>(b,&QAbstractButton::clicked);
        QTest::mouseClick(root->windowHandle(),Qt::LeftButton,Qt::NoModifier,pos,8);
        flush();
        if(spy)event["clicked"]=spy->count();
        const bool reached=!spy||spy->count()>0;
        event["result"]=reached?"dispatched":"intercepted";
        record(event);
        if(!reached)qWarning()<<"No button signal"<<event;
        return reached;
    }
    static bool tab(QTabBar *bar,int n){
        if(!bar||bar->count()<=n||n<0)return false;
        flush();return hit(bar,okww::review::actionId(bar)+"/"+QString::number(n),bar->tabRect(n).center())&&bar->currentIndex()==n;
    }
    static bool item(QListWidget *list,int n){
        if(!list||n<0||n>=list->count())return false;
        flush();
        list->scrollToItem(list->item(n));flush();
        const auto rect=list->visualItemRect(list->item(n));
        return rect.isValid()&&hit(list->viewport(),list->objectName()+"/"+QString::number(n),rect.center())&&list->currentRow()==n;
    }
    static bool go(QWidget *root,const QString &page) {
        const auto tab=page=="axis"?QString("teamHub"):page;
        for(auto button:root->findChildren<QToolButton*>()){
            if(!button->isVisible()||button->property("topPage").toString()!=tab)continue;
            if(!hit(button,"top/"+tab)||!button->isChecked())return false;
            if(page=="axis" && !visible<QWidget>(root,"axis"))
                return click(root,"跑轴专属台")&&visible<QWidget>(root,"axis");
            if(page=="endgame" && !visible<QWidget>(root,"endgame"))
                return click(root,"高难")&&visible<QWidget>(root,"endgame");
            if(page=="teamHub" && !visible<QWidget>(root,"teamHub"))
                return click(root,"队伍与工坊")&&visible<QWidget>(root,"teamHub");
            return true;
        }
        return false;
    }
    static QAbstractButton *button(QWidget *root,const QString &name){
        for(auto b:root->findChildren<QAbstractButton*>())
            if(b->isVisible()&&(b->objectName()==name||b->property("auditId").toString()==name||b->text()==name||okww::review::actionId(b)==name))return b;
        return nullptr;
    }
    static bool click(QWidget *root,const QString &name){return hit(button(root,name),name);}
    static bool boundary(QWidget *w,QString name,QString intent){
        qApp->setProperty("reviewAction",QVariant{});qApp->setProperty("reviewCopySize",0);
        if(!click(w,name))return false;
        auto seen=qApp->property("reviewAction").toString();const bool sent=seen==intent;
        const bool nonempty=intent!="copy"||qApp->property("reviewCopySize").toInt()>0;
        record({{"boundary",name},{"expected",intent},{"recorded",seen},{"nonempty",nonempty}});
        return sent&&nonempty;
    }
    static bool choose(QComboBox *box,int n){
        if(!box||n<0||n>=box->count())return false;
        const auto id=box->objectName();QPointer<QComboBox> current(box);QPointer<QWidget> owner(box->window());
        if(!hit(box,id,QPoint(box->width()-11,box->height()/2))||!current)return false;
        auto view=box->view();
        const bool shown=QTest::qWaitFor([&]{return view->isVisible();},400);
        QWidget *target=shown?static_cast<QWidget*>(view):box;
        if(!shown&&QApplication::activePopupWidget()){QTest::keyClick(view,Qt::Key_Escape);flush();}
        QTest::keyClick(target,Qt::Key_Home);
        for(int i=0;i<n;++i)QTest::keyClick(target,Qt::Key_Down);
        if(shown)QTest::keyClick(target,Qt::Key_Return);
        QTest::qWaitFor([]{return !QApplication::activePopupWidget();},350);flush();
        // Native editors are rebuilt after the asynchronous task_config reply.
        // Resolve the replacement without reading a deleted popup or editor.
        if(!current&&owner&&!id.isEmpty())current=visible<QComboBox>(owner,id);
        record({{"choice",id},{"popup",shown},{"requested",n},{"actual",current?current->currentIndex():-1}});
        return current&&current->currentIndex()==n;
    }
    static bool type(QLineEdit *line,const QString &ascii){
        if(!hit(line))return false;
        QTest::keyClick(line,Qt::Key_A,Qt::ControlModifier);
        if(ascii.isEmpty())QTest::keyClick(line,Qt::Key_Backspace);
        else QTest::keyClicks(line,ascii);
        flush();record({{"typed",line->objectName()},{"accepted",line->text()==ascii}});
        return line->text()==ascii;
    }
    template<typename T> static T *visible(QWidget *root,const QString &id){
        for(auto w:root->findChildren<T*>())if(w->isVisible()&&(w->objectName()==id||okww::review::actionId(w)==id))return w;
        return nullptr;
    }
    static bool number(QWidget *root,const QString &id,QString n){
        auto spin=visible<QAbstractSpinBox>(root,id);if(!spin||!hit(spin,id))return false;
        QPointer<QAbstractSpinBox> safe(spin);
        QTest::keyClick(spin,Qt::Key_A,Qt::ControlModifier);
        QTest::keyClicks(spin,n);
        if(safe)QTest::keyClick(spin,Qt::Key_Return);
        flush();const bool written=!safe||qFuzzyCompare(safe->property("value").toDouble()+1,n.toDouble()+1);
        record({{"number",id},{"accepted",written}});return written;
    }
    // A test dialog is accepted only after the requested field has been filled.
    // This helper is scoped to temporary QA windows, never a user's application.
    static bool modal(std::function<bool()> launch,std::function<bool(QDialog*)> respond){
        QObject scopeGuard;bool answered=false;
        QTimer::singleShot(70,&scopeGuard,[&]{
            auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)for(auto w:QApplication::topLevelWidgets())if(w->isVisible()&&w->isModal()){
                dialog=qobject_cast<QDialog*>(w);if(dialog)break;
            }
            if(!dialog)return;
            QPointer<QDialog> safe(dialog);answered=respond(dialog);
            if(safe&&safe->isVisible()){answered=false;safe->reject();}
        });
        const bool clicked=launch();return clicked&&answered;
    }
    static bool answer(QWidget *w,const QString &id,QString text){
        return modal([=]{return click(w,id);},[=](QDialog *d){
            auto entry=qobject_cast<QInputDialog*>(d);if(!entry)return false;
            if(entry->inputMode()==QInputDialog::IntInput){
                auto spin=entry->findChild<QSpinBox*>();if(!spin||!hit(spin,id+"/input"))return false;
                QTest::keyClick(spin,Qt::Key_A,Qt::ControlModifier);QTest::keyClicks(spin,text);
            }else if(!type(entry->findChild<QLineEdit*>(),text))return false;
            auto buttons=d->findChild<QDialogButtonBox*>();
            return buttons&&hit(buttons->button(QDialogButtonBox::Ok),id+"/ok");
        });
    }
    static bool confirm(QWidget *w,const QString &id,QMessageBox::StandardButton answer){
        return modal([=]{return click(w,id);},[=](QDialog *d){
            auto box=qobject_cast<QMessageBox*>(d);return box&&hit(box->button(answer),id+"/confirm");
        });
    }
    static bool picker(QWidget *w,QString id,QString path,bool saving,QMessageBox::StandardButton follow=QMessageBox::NoButton){
        const auto old=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,true);
        QObject guard;bool confirmed=follow==QMessageBox::NoButton;
        const bool ok=modal([=]{return click(w,id);},[=,&guard,&confirmed](QDialog *d){
            auto fd=qobject_cast<QFileDialog*>(d);if(!fd)return false;
            if(path.isEmpty()){
                auto bar=fd->findChild<QDialogButtonBox*>();
                return bar&&hit(bar->button(QDialogButtonBox::Cancel),id+"/cancel");
            }
            auto line=fd->findChild<QLineEdit*>("fileNameEdit");
            if(!type(line,path))return false;
            if(auto popup=QApplication::activePopupWidget()){QTest::keyClick(popup,Qt::Key_Escape);flush();}
            if(line->text()!=path)return false;
            auto bar=fd->findChild<QDialogButtonBox*>();
            if(!confirmed)QTimer::singleShot(110,&guard,[=,&confirmed]{
                auto mb=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());if(!mb)return;
                confirmed=hit(mb->button(follow),id+"/prompt");if(!confirmed)mb->reject();
            });
            return bar&&hit(bar->button(saving?QDialogButtonBox::Save:QDialogButtonBox::Open),id+"/file");
        });
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,old);
        return ok&&confirmed;
    }
    static QString payload(QListWidget *team){
        QStringList names;
        if(team)for(int i=0;i<team->count();++i)names<<team->item(i)->data(Qt::UserRole).toString();
        return names.join(',');
    }
    static void state(QWidget *root,QString title){
        auto list=root->findChild<QListWidget*>("endgameTeamSlots");
        auto modes=root->findChild<QListWidget*>("endgameModes");
        auto group=root->findChild<QComboBox*>("endgameTeamGroup");
        auto status=root->findChild<QLabel*>("endgameTeamStatus");
        record({{"checkpoint",title},{"mode",modes->currentRow()},{"group",group->currentIndex()},
                {"slot",list->currentRow()},{"team",payload(list)},{"status",status->text()}});
    }
};
