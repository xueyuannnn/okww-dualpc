#pragma once
#include "aurora.hpp"
#include "light_tone.hpp"
#include <QSyntaxHighlighter>
#include <QRegularExpression>
#include <QPainterPath>

namespace okww::aurora {
class SyntaxInk final:public QSyntaxHighlighter{
    bool log_;
  public:
    explicit SyntaxInk(QPlainTextEdit *editor,bool log=false):QSyntaxHighlighter(editor->document()),log_(log){}
  protected:
    void highlightBlock(const QString &text)override{
        const bool dark=qApp->palette().window().color().lightness()<128;
        auto emphasize=[this,&text](const QRegularExpression &expr,const QColor &color){
            auto matches=expr.globalMatch(text);
            while(matches.hasNext()){auto m=matches.next();setFormat(m.capturedStart(),m.capturedLength(),color);}
        };
        if(log_){
            static const QRegularExpression timestamp(R"(^\[?\d{2}:\d{2}:\d{2}(?:\.\d+)?\]?)");
            static const QRegularExpression group(R"(\[[A-Z][A-Z0-9_: ]*\]|工坊|运行目录|配置目录|诊断|离线验收|已加载|已保存)");
            static const QRegularExpression warn(R"(警告|超时|恢复|重试|WARN)");
            static const QRegularExpression failure(R"(错误|异常|失败|中断|ERROR|FATAL|EXCEPTION)");
            emphasize(timestamp,QColor(dark?"#9eacc9":controls::day().muted));emphasize(group,QColor(dark?"#97cdf5":controls::day().onTint));
            emphasize(warn,QColor(dark?"#eed096":"#884807"));emphasize(failure,QColor(dark?"#ff9abd":"#a62747"));
        }else{
            static const QRegularExpression word(R"(\b(?:void|int|double|float|bool|class|struct|include|const|auto|return|if|else|switch|try|catch|def|import|from|while|public|self|True|False|for|in|nullptr|false|true)\b)");
            static const QRegularExpression number(R"(\b\d+(?:\.\d+)?\b)");
            static const QRegularExpression string(R"(["'][^"']*["'])");
            static const QRegularExpression comment(R"(//[^\n]*|^\s*#(?!include)[^\n]*)");
            emphasize(word,QColor(dark?"#b593fa":controls::day().onTint));emphasize(number,QColor(dark?"#83d5e3":"#186b75"));
            emphasize(string,QColor(dark?"#efc58e":"#8c4b10"));emphasize(comment,QColor(dark?"#91a7bd":controls::day().muted));
        }
    }
};
class FormationDelegate final:public QStyledItemDelegate{
    QString root_;bool offer_;
  public:
    FormationDelegate(const QString &root,QObject *host,bool offer=false):QStyledItemDelegate(host),root_(root),offer_(offer){}
    QSize sizeHint(const QStyleOptionViewItem &o,const QModelIndex &)const override{
        if(offer_)return {qMax(141,(o.widget?o.widget->width()-46:404)/2),128};
        return {qMax(168,o.widget?o.widget->width()-24:250),69};
    }
    void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &idx)const override{
        const bool dark=o.palette.window().color().lightness()<128;
        p->save();p->setClipRect(o.rect);p->setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        const auto r=o.rect.adjusted(3,4,-4,-4);
        const bool on=o.state&QStyle::State_Selected,hover=o.state&QStyle::State_MouseOver;
        p->setBrush(QColor(dark?(on?"#483978":hover?"#35425c":"#29334c"):
                                      (on?controls::day().tint:hover?controls::day().hover:controls::day().surface)));
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(r,9,9);
        const auto info=idx.data(Qt::UserRole).toJsonObject();
        const auto faces=info["team"].toArray();
        const bool cached=info["cached_entry"].toBool();
        auto left=r.left()+11;
        auto font=o.font;
        auto line=[&](const QString &s,QRect bounds,int size,QColor color,bool bold=false,Qt::Alignment align=Qt::AlignLeft){
            font.setPixelSize(size);font.setBold(bold);p->setFont(font);p->setPen(color);
            p->drawText(bounds,align|Qt::AlignVCenter,p->fontMetrics().elidedText(s,Qt::ElideRight,qMax(0,bounds.width())));
        };
        const auto count=qMin(3,int(faces.size()));
        const int step=offer_?40:r.width()>295?38:28;
        const int size=step-4;
        int origin=offer_?left:r.right()-count*step-8;
        const int top=offer_?r.top()+30:r.center().y()-size/2;
        for(int j=0;j<count;j++){
            const auto art=classic::characterPortrait(root_,faces[j].toString());
            QRectF square(origin+step*j,top,size,size);
            p->setBrush(QColor(dark?"#36405d":controls::day().tint));p->setPen(QColor(dark?"#586685":controls::day().line));p->drawEllipse(square);
            if(!art.isNull()){
                QPainterPath path;path.addEllipse(square);p->save();p->setClipPath(path);
                p->drawPixmap(square,art,QRectF(art.rect()));p->restore();
            }
        }
        const int w=offer_?r.width()-21:qMax(53,origin-left-6);
        line(idx.data().toString(),QRect(left,r.top()+7,w,22),offer_?14:15,QColor(dark?"#f1f3ff":controls::day().ink),true);
        const auto mode=info["mode"].toString();
        auto source=mode=="import"?"工坊方案":mode=="builtin"?"内置代码":"本地编队";
        if(!offer_)line(QString("%1 人  ·  %2").arg(faces.size()).arg(source),QRect(left,r.top()+30,w,21),12,QColor(dark?"#b9c0d5":controls::day().muted));
        else{
            auto title=cached?info["caption"].toString():QString("%1  ·  未联网展示").arg(source);
            if(!cached&&!qApp->property("offlineReview").toBool())title=QString("%1  ·  保存在本机").arg(source);
            line(title,QRect(left,r.top()+67,w,18),11,QColor(dark?"#b6c2d8":controls::day().muted));
            auto footer=QRect(left,r.bottom()-28,w,22);
            p->setBrush(QColor(dark?(on||hover?"#7750d3":"#51418a"):(on||hover?controls::day().accentHover:controls::day().accent)));p->setPen(Qt::NoPen);p->drawRoundedRect(footer,5,5);
            line(cached?"选择并查看简介":"切换到本地队伍",footer,12,QColor("#f6f2ff"),true,Qt::AlignCenter);
        }
        p->restore();
    }
};
class FormationOffers final:public QListWidget{
    // Derive the columns from the stable outer width, not the viewport.
    // Toggling a vertical scrollbar used to alternate between one and two
    // columns while the user was pressing a card, so release hit empty space.
    void resizeEvent(QResizeEvent *e)override{
        QListWidget::resizeEvent(e);
        const int available=width()-36;
        const QSize next(qMax(100,available/(available>=316?2:1)),128);
        if(next!=gridSize())setGridSize(next);
    }
};
} // namespace okww::aurora
