// Standalone UI token regression. Links Qt6 Widgets/Gui/Core; no config, game or device access.
#include "../ui/control_theme.hpp"
#include <QPushButton>
#include <QDebug>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace {
double luminance(QColor c) {
    const auto f=[](double channel) {
        return channel<=0.04045?channel/12.92:std::pow((channel+0.055)/1.055,2.4);
    };
    return .2126*f(c.redF())+.7152*f(c.greenF())+.0722*f(c.blueF());
}
double ratio(const char *a, const char *b) {
    auto x=luminance(QColor(a)),y=luminance(QColor(b));
    return (std::max(x,y)+.05)/(std::min(x,y)+.05);
}
}
int main(int argc,char **argv) {
    QApplication application(argc,argv);
    using namespace okww::controls;
    int checks=0,failures=0;
    const auto check=[&](bool ok,const char *why){++checks;if(!ok){++failures;qWarning()<<day().id<<why;}};
    const auto originalDark=buttons(true);
    check(&dayFor("unknown")==&blueDay,"invalid tone must fall back to blue");
    for (const auto scheme:{&greenDay,&blueDay,&violetDay}) {
        selectDay(scheme->id);const auto &d=day();
        check(&d==scheme,"tone lookup");
        QPalette light;
        light.setColor(QPalette::Window,QColor(d.bg));
        light.setColor(QPalette::Highlight,QColor(d.accent));
        application.setPalette(light);
        check(!dark(),"light detection");
        for(auto fill:{d.accent,d.accentHover,d.accentDown})
            check(ratio("#ffffff",fill)>=4.5,"white on primary");
        check(ratio(d.ink,d.bg)>=4.5,"plain text");
        check(ratio(d.muted,d.bg)>=4.5,"caption");
        check(ratio(d.onTint,d.tint)>=4.5,"selected");
        check(ratio(d.onTint,d.tintHover)>=4.5,"pressed");
        check(ratio(d.ink,d.surface)>=4.5,"secondary");
        const auto style=buttons(false);
        check(style.contains(d.accent)&&style.contains(d.tint)&&style.contains(d.ink),"button styles");
        check(!style.contains(QRegularExpression("%[1-9]")),"placeholder leak");
        check(panel({}).contains(d.accent)&&panel({}).contains(d.bg),"dialog styles");
        QPushButton probe("check");
        check(plate(probe)==QColor(d.surface),"plate");
        check(plate(probe,true)==QColor(d.tint),"selected plate");
        probe.setEnabled(false);
        check(plate(probe)==QColor(d.disabled),"disabled");
        check(buttons(true)==originalDark,"day choice changed dark styling");
        QPalette night;
        night.setColor(QPalette::Window,QColor("#0e111b"));
        application.setPalette(night);
        check(dark(),"dark detection");
        check(plate(probe)==QColor("#222b40"),"dark plate");
        check(panel({}).contains("#101425"),"dark dialog");
        qInfo()<<d.id<<"min caption contrast:"<<ratio(d.muted,d.bg)<<"primary:"<<ratio("#ffffff",d.accent);
    }
    qInfo()<<"checks"<<checks<<"failed"<<failures;
    return failures?1:0;
}
