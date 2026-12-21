#pragma once
#include "classic_ui.hpp"
#include <cmath>

// Per-dungeon local presets. Only values present in the task catalog can be
// restored; never retain file paths, clipboard text, an inventory count or a
// pending launch. The echo page has no configurable execution fields.
namespace okww {
class GuidePresets : public QWidget {
    QComboBox *list_ = new classic::ComboBox;
    QPushButton *store_ = new QPushButton("另存"), *apply_ = new QPushButton("应用"), *erase_ = new QPushButton("删除");
    QString task_;
    static QString defaultName(){return "默认方案";}
    bool editable_=true;
    static QJsonObject fieldsOf(const QJsonObject &task) {
        QJsonObject result;
        for(const auto &raw:task["fields"].toArray()){
            auto field=raw.toObject();auto key=field["key"].toString();
            // Only catalog-defined, non-sensitive settings may enter a local
            // scheme. In particular, do not duplicate any account profiles.
            const auto kind=field["kind"].toString();
            if(key.isEmpty()||field["secret"].toBool()||field["raidInternal"].toBool()||
               key=="Account Profiles"||!QStringList{"boolean","integer","number","select","multi_selection"}.contains(kind))continue;
            const auto v=field.value("value").isUndefined()?field.value("default"):field.value("value");
            if(v.isBool()||v.isDouble()||v.isString()||(kind=="multi_selection"&&v.isArray()))result[key]=v;
        }
        return result;
    }
    void availability(){
        const bool selected=editable_&&list_->currentIndex()>0;
        erase_->setEnabled(selected);
        erase_->setToolTip(selected?"删除本机方案，不改变当前参数":"没有可删除的本机方案。");
    }
  public:
    std::function<void(const QString&,const QJsonObject&)> restore;
    std::function<QJsonObject()> capture;
    std::function<bool(const QString&,const QJsonArray&)> save;
    std::function<QJsonArray(const QString&)> load;
    std::function<void(const QString&)> report;
    std::function<QString(const QString&)> active;
    std::function<bool(const QString&,const QString&,const QJsonObject&)> choose;
    GuidePresets(){
        using namespace aurora;
        setObjectName("guidePresets");
        auto layout=new QHBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(5);
        layout->addWidget(label("·  配置方案","caption"));layout->addWidget(list_,1);
        list_->setPlaceholderText("选择方案");list_->setObjectName("guidePresetList");
        list_->setMinimumWidth(116);list_->setMaximumWidth(172);list_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        store_->setObjectName("guidePresetSave");apply_->setObjectName("guidePresetApply");erase_->setObjectName("guidePresetDelete");
        apply_->setParent(this);apply_->hide();
        for(auto b:{store_,erase_}){b->setProperty("chip",true);b->setCursor(Qt::PointingHandCursor);layout->addWidget(b);}
        connect(list_,&QComboBox::currentIndexChanged,this,[this]{availability();});
        connect(store_,&QPushButton::clicked,this,[this]{
            const auto id=task_;auto values=capture();
            if(values.isEmpty()){report("请等待配置自动保存后再另存。");return;}
            bool ok=false;
            const auto name=QInputDialog::getText(this,"另存副本方案","仅保存在本机。方案名称：",QLineEdit::Normal,{},&ok).trimmed();
            if(!ok||name.isEmpty()||id!=task_)return;
            if(name.size()>40||name==defaultName()){report("请用 40 字以内并且不为「默认方案」的名称。");return;}
            auto items=load(id);int ix=-1;
            for(int i=0;i<items.size();++i)if(items[i].toObject()["name"].toString().compare(name,Qt::CaseInsensitive)==0){ix=i;break;}
            if(ix>=0&&QMessageBox::question(this,"替换方案","要替换此副本的同名方案吗？",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
            QJsonObject entry{{"name",name},{"values",values}};
            if(ix>=0)items[ix]=entry;else items.append(entry);
            if(save(id,items)&&(!choose||choose(id,name,values))){bind(id,name);report("已另存至本机 · "+name);}
        });
        connect(erase_,&QPushButton::clicked,this,[this]{
            const auto id=task_,name=list_->currentText();if(name.isEmpty()||name==defaultName())return;
            if(QMessageBox::question(this,"删除本机方案","确认删除「"+name+"」？不改变当前参数。",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
            QJsonArray items;for(const auto &v:load(id))if(v.toObject()["name"].toString()!=name)items.append(v);
            if(save(id,items)){if(choose)choose(id,defaultName(),{});bind(id);report("本机方案已删除。");}
        });
        connect(list_,&QComboBox::activated,this,[this](int){
            const auto id=task_,name=list_->currentText();
            const auto before=active?active(id):defaultName();
            if(name.isEmpty()||name==before)return;
            const auto values=list_->currentData().toJsonObject();
            const auto previous=capture?capture():QJsonObject{};
            if(previous.isEmpty()||!choose||!choose(id,name,previous)){bind(id,before);return;}
            if(!values.isEmpty())restore(id,values);
            else if(report)report("已切换到默认方案");
        });
    }
    void bind(const QString &id,QString selected={}){
        setVisible(id!="DailyTask2");
        if(id=="DailyTask2")return;
        if(selected.isEmpty())selected=active?active(id):defaultName();
        QSignalBlocker guard(list_);
        task_=id;list_->clear();list_->addItem(defaultName());
        for(const auto &v:load(id)){
            auto row=v.toObject();const auto name=row["name"].toString().trimmed();
            if(name==defaultName())list_->setItemData(0,row["values"].toObject());
            else if(!name.isEmpty()&&row.value("values").isObject())list_->addItem(name,row["values"].toObject());
        }
        const auto idx=list_->findText(selected);list_->setCurrentIndex(idx<0&&list_->count()?0:idx);
        store_->setToolTip(id=="MergeEchoTask"?"只保存两项本地候选规则，不保存粘贴内容或库存。":"另存当前副本已应用的参数，不保存队伍和目录。");
        availability();
    }
    void setEditableTask(bool available){
        editable_=available;
        list_->setEnabled(available);store_->setEnabled(available);
        list_->setPlaceholderText(available?"选择方案":"无可调参数");
        if(!available){list_->setCurrentIndex(0);store_->setToolTip("此任务没有可单独保存的参数。");}
        else if(task_=="MultiAccountDailyTask")store_->setToolTip("仅保存本任务的运行选项，不包含账号资料。");
        availability();
    }
    static QJsonObject captureFields(const QJsonObject &task){return fieldsOf(task);}
    static bool prepare(const QJsonObject &task,const QJsonObject &values,QList<QPair<QString,QJsonValue>> &changes){
        const auto current=fieldsOf(task);
        if(current.isEmpty()||values.isEmpty())return false;
        for(auto itr=values.begin();itr!=values.end();++itr){
            if(!current.contains(itr.key())||current.value(itr.key()).type()!=itr.value().type())return false;
        }
        for(auto raw:task["fields"].toArray()){
            const auto field=raw.toObject();const auto key=field["key"].toString();
            if(!values.contains(key)||values.value(key)==current.value(key))continue;
            const auto v=values.value(key);const auto options=field["options"].toArray();
            const auto kind=field["kind"].toString();
            if(kind=="multi_selection"){
                if(!v.isArray())return false;
                QJsonArray seen;
                for(auto option:v.toArray()){
                    if(!options.contains(option)||seen.contains(option))return false;
                    seen.append(option);
                }
            }else if(!options.isEmpty()&&!options.contains(v))return false;
            if(v.isDouble()){
                const double n=v.toDouble();
                if(!std::isfinite(n)||(kind=="integer"&&n!=v.toInt(-1))||
                   n<field["minimum"].toDouble(0.)||n>field["maximum"].toDouble(1e9))return false;
                if((key=="Which Tacet Suppression to Farm"||key=="Which Forgery Challenge to Farm"||
                    key=="Which Boss Challenge to Teleport"||key=="Which Weekly Boss to Teleport"||
                    key=="Which Special Nightmare to Teleport")&&n<1)return false;
            }
            changes.append({key,v});
        }
        return true;
    }
};
} // namespace okww
