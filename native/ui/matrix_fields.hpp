#pragma once
#include <QtWidgets>
#include <array>
#include <functional>

namespace okww::matrix_ui {
// Keep the three numeric inputs in fixed rows. The catalog supplies the range
// and current value; the task_config callback remains the only write path.
class Fields final: public QWidget {
    const std::array<QString,3> keys_{"F Start Delay","F Grace Timeout","Retry Count"};
    std::array<QAbstractSpinBox*,3> inputs_{};
    std::array<QWidget*,3> rows_{};
  public:
    std::function<void(QString,QJsonValue)> save;
    explicit Fields(QWidget *parent=nullptr):QWidget(parent){
        setObjectName("matrixFields");
        setStyleSheet(QStringLiteral(
            "QWidget#matrixFields QToolButton { min-height:0; min-width:0; margin:0; padding:0;"
            "border-radius:5px; font-size:17px; }"
            "QWidget#matrixFields QAbstractSpinBox { min-height:0; min-width:0; padding:2px 8px; }"));
        auto stack=new QVBoxLayout(this);
        stack->setContentsMargins(0,0,0,0);stack->setSpacing(4);
        const std::array<QString,3> captions{"F 后等待","未锁定保护","失败重试"};
        for(int i=0;i<3;++i){
            auto panel=rows_[i]=new QWidget;
            auto line=new QHBoxLayout(panel);line->setContentsMargins(0,0,0,0);line->setSpacing(5);
            auto label=new QLabel(captions[i]);label->setObjectName("caption");
            line->addWidget(label,2);
            auto entry=new QWidget;
            auto tools=new QHBoxLayout(entry);tools->setContentsMargins(0,0,0,0);tools->setSpacing(3);
            auto commit=[this,i](QJsonValue value){
                if(auto fn=save;fn&&isVisible()&&isEnabled())fn(keys_[i],value);
            };
            if(i==2){
                auto number=new QSpinBox;inputs_[i]=number;
                number->setSuffix(" 次");
                connect(number,&QSpinBox::valueChanged,this,[commit](int value){commit(value);});
            }else{
                class Seconds final:public QDoubleSpinBox{
                    QString textFromValue(double value)const override{
                        auto s=QDoubleSpinBox::textFromValue(value);
                        const auto decimal=s.indexOf(locale().decimalPoint());
                        while(decimal>=0 && s.size()>decimal+3 && s.endsWith('0'))s.chop(1);
                        return s;
                    }
                };
                auto number=new Seconds;inputs_[i]=number;
                number->setDecimals(5);number->setSuffix(" s");number->setSingleStep(.05);
                connect(number,&QDoubleSpinBox::valueChanged,this,[commit](double value){commit(value);});
            }
            auto input=inputs_[i];
            input->setKeyboardTracking(false);input->setButtonSymbols(QAbstractSpinBox::NoButtons);
            input->setObjectName("field-"+keys_[i]);input->setAccessibleName(captions[i]);
            input->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);input->setFixedHeight(28);
            label->setBuddy(input);tools->addWidget(input,1);
            for(int direction:{-1,1}){
                auto b=new QToolButton;b->setText(direction<0?"−":"＋");b->setFixedSize(28,28);
                b->setObjectName(QStringLiteral("matrixStep%1%2").arg(i).arg(direction<0?"Down":"Up"));
                b->setAccessibleName((direction<0?QStringLiteral("减少"):QStringLiteral("增加"))+captions[i]);
                b->setCursor(Qt::PointingHandCursor);b->setToolTip(b->accessibleName());
                connect(b,&QToolButton::clicked,input,[=]{if(direction<0)input->stepDown();else input->stepUp();});
                tools->addWidget(b);
            }
            line->addWidget(entry,3);stack->addWidget(panel);
        }
        setFixedHeight(92);
    }
    bool handles(const QString &key)const{
        for(const auto &name:keys_)if(name==key)return true;
        return false;
    }
    void sync(const QJsonObject &task) {
        for(int i=0;i<3;++i){
            QJsonObject f;
            for(const auto &v:task["fields"].toArray())if(v.toObject()["key"]==keys_[i]){f=v.toObject();break;}
            const auto val=f.contains("value")?f["value"]:f["default"];
            auto box=inputs_[i];QSignalBlocker blocked(box);
            const bool valid=f["minimum"].isDouble()&&f["maximum"].isDouble()&&val.isDouble();
            rows_[i]->setEnabled(valid);
            if(!valid){rows_[i]->setToolTip("当前配置未提供此参数");continue;}
            if(auto number=qobject_cast<QSpinBox*>(box)){
                number->setRange(f["minimum"].toInt(),f["maximum"].toInt());number->setValue(val.toInt());
            }else if(auto seconds=qobject_cast<QDoubleSpinBox*>(box)){
                seconds->setRange(f["minimum"].toDouble(),f["maximum"].toDouble());seconds->setValue(val.toDouble());
            }
            rows_[i]->setToolTip(f["label"].toString()+"  ·  "+QString::number(f["minimum"].toDouble())+
                " – "+QString::number(f["maximum"].toDouble()));
        }
    }
};
} // namespace okww::matrix_ui
