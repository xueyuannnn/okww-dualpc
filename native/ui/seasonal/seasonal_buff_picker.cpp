#include "../popup_combo.hpp"
#include "../control_theme.hpp"
#include "seasonal_buff_picker.hpp"
#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFrame>
#include <QGridLayout>
#include <QHideEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTextLayout>
#include <QTimer>
#include <algorithm>

namespace okww::seasonal {
namespace {
using namespace Qt::Literals::StringLiterals;
QString revision(const Card &b) {
    const QJsonArray fields{b.key, b.name, b.effect, b.describedMaxUses, b.quality};
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(fields).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

QLabel *label(QString value, const char *name) {
    auto *l = new QLabel;
    l->setObjectName(QString::fromLatin1(name));
    l->setTextFormat(Qt::PlainText);
    l->setText(value);
    return l;
}
QPushButton *action(QString text, const char *name, int width) {
    auto *b = new QPushButton(text);
    b->setObjectName(QString::fromLatin1(name));
    b->setAutoDefault(false);
    b->setFixedSize(width, 36);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}
void line(QLabel *l, const QString &full) {
    l->setText(l->fontMetrics().elidedText(full, Qt::ElideRight, qMax(120, l->width() - 2)));
    l->setToolTip(full.toHtmlEscaped());
    l->setAccessibleName(full);
}

// Native, focusable button. Paint plain text even when data contains markup-like content.
class Choice final : public QAbstractButton {
  public:
    Card card;
    QImage iconImage;
    explicit Choice(Card value) : card(std::move(value)) {
        setObjectName(u"buffCard_"_s + QString::number(card.id));
        setProperty("referenceKey", card.key);
        setAccessibleName(card.name);
        setAccessibleDescription(card.effect);
        setToolTip(u"<b>%1</b><br/>%2"_s.arg(card.name.toHtmlEscaped(),
                   card.effect.toHtmlEscaped().replace(u'\n', u"<br/>"_s)));
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setCheckable(true);
        setMinimumHeight(104);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    QSize sizeHint() const override { return {260, 155}; }
    void nextCheckState() override {} // the owning draft, not the native toggle, is authoritative
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const bool on = isChecked();
        const bool night=controls::dark();
        const auto box = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        const QColor tone(card.quality >= 5 ? (night?"#f0c484":"#7d430a") :
                          card.quality > 0 ? (night?"#dfcdff":"#553186") : (night?"#ccd8ff":"#254890"));
        p.setPen(Qt::NoPen);
        p.setBrush(controls::plate(*this,on));
        p.drawRoundedRect(box, 12, 12);
        const bool compact = height() < 147;
        p.save();
        if (compact) { p.translate(2, -2); p.scale(0.78,0.78); }
        const auto center = QPointF(43, 40);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(night?"#191e33":"#ffffff"));
        p.drawRoundedRect(QRectF(18,15,50,50), 12, 12);
        if (!iconImage.isNull()) {
            p.drawImage(QRectF(21,18,44,44),iconImage);
        } else {
            p.save();
            p.translate(center);
            p.rotate(45);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(tone, 1.7));
            p.drawRoundedRect(QRectF(-12,-12,24,24), 3, 3);
            p.drawRoundedRect(QRectF(-6,-6,12,12), 2, 2);
            p.rotate(-45);
            p.drawLine(QPointF(0,-18), QPointF(0,18));
            p.restore();
        }
        p.restore();
        QFont f = font();
        f.setPixelSize(compact ? 15 : 17);
        const int indent = compact ? 63 : 80;
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(QColor(night?"#f3f4ff":"#253550"));
        p.drawText(QRect(indent,compact?6:13,width()-indent-52,26),Qt::AlignVCenter|Qt::AlignLeft,
                   p.fontMetrics().elidedText(card.name, Qt::ElideRight, width()-indent-52));
        f.setPixelSize(12);
        f.setWeight(QFont::Medium);
        p.setFont(f);
        QString tag = card.quality > 0 ? u"%1 星信物"_s.arg(card.quality) : u"增幅回路"_s;
        if(card.quality>0)tag += card.permanent ? u" · 常驻"_s : u" · 轮换"_s;
        if (card.describedMaxUses > 0) tag += u" · 最多 %1 次"_s.arg(card.describedMaxUses);
        else if(card.unlimited)tag += u" · 不限次"_s;
        p.setPen(tone);
        p.drawText(QRect(indent,compact?27:40,width()-indent-35,22), Qt::AlignVCenter|Qt::AlignLeft, tag);
        const QPointF radio(width()-28, 31);
        p.setPen(Qt::NoPen);
        p.setBrush(on ? QColor(night?"#6746be":controls::day().accent) : QColor(night?"#586687":"#bac8e0"));
        p.drawEllipse(radio, 10, 10);
        if (on) {
            p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(radio + QPointF(-4,0), radio + QPointF(-1,3));
            p.drawLine(radio + QPointF(-1,3), radio + QPointF(5,-4));
        }
        f.setPixelSize(compact ? 13 : 14);
        f.setWeight(QFont::Normal);
        p.setFont(f);
        p.setPen(QColor(night?"#e1e8ff":"#374666"));
        const auto effect = card.effect.isEmpty() ? u"效果待核对，请以游戏内说明为准。"_s :
                            QString(card.effect).replace(u'\n',u' ');
        const int available = width() - 36;
        const int top = compact ? 53 : 74;
        const int step = qMax(compact ? 18 : 21, p.fontMetrics().height() + (compact ? 0 : 1));
        const int rows = qMax(1, (height()-top-7)/step);
        QTextLayout text(effect, f);
        QTextOption opt;
        opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        text.setTextOption(opt);
        text.beginLayout();
        for (int n = 0; n < rows; ++n) {
            auto l = text.createLine();
            if (!l.isValid()) break;
            l.setLineWidth(available);
            if (n == rows-1 && l.textStart() + l.textLength() < effect.size()) {
                p.drawText(QRect(18,top+n*step,available,step), Qt::AlignLeft|Qt::AlignVCenter,
                           p.fontMetrics().elidedText(effect.mid(l.textStart()),Qt::ElideRight,available));
            } else l.draw(&p,QPointF(18,top+n*step));
        }
        text.endLayout();
    }
};
} // namespace
class BuffPicker::Impl final : public QObject {
  public:
    BuffPicker &dlg;
    const bool sea;
    CatalogSync &sync;
    QTimer timer;
    const QJsonObject previous;
    QJsonObject draft;
    const QString groupKey;
    QLabel *status, *selected, *hint, *empty, *notice;
    QComboBox *team, *phase, *protocolMenu;
    QPushButton *refresh, *automatic, *clear, *apply, *verify;
    QStackedWidget *stack;
    QGridLayout *grid;
    QHBoxLayout *tabs;
    QList<QPushButton *> tabButtons;
    QList<Choice *> buttons;
    int side = 0;
    int protocolId = 0;
    QString preferred;
    int resolvedCycle = 0;
    QByteArray drawn;
    bool touched = false;

    Impl(BuffPicker &dialog, Challenge game, const QString &profile, const QJsonObject &original,
         const QList<TeamScope> &scopes, const QString &initial, QNetworkAccessManager *network)
        : dlg(dialog), sea(game == Challenge::Sea), sync(*(network?new CatalogSync(game,profile,this,network):CatalogSync::shared(game,profile))), previous(original), draft(original),
          groupKey(sea ? u"whiwa"_s : u"dpmatrix"_s) {
        if (sea && initial == u"lower") side = 1;
        dlg.setObjectName(u"seasonalBuffPicker"_s);
        dlg.setWindowTitle(sea ? u"冥歌海墟 · 全部信物"_s : u"终焉矩阵 · 增幅回路"_s);
        dlg.setStyleSheet(controls::panel(QStringLiteral(R"(
            QDialog#seasonalBuffPicker QPushButton, QDialog#seasonalBuffPicker QComboBox {
                min-height:32px; padding:0 10px; font-size:14px;
            }
            QLabel#buffSelected { font-size:15px; font-weight:600; }
            QLabel#buffEmpty { font-size:16px; }
            QLabel#buffKicker { font-weight:600; }
        )")));
        dlg.setMinimumSize(700, 512);
        const auto bounds = dlg.screen()->availableGeometry().size() - QSize(48, 80);
        dlg.resize(QSize(920, 654).boundedTo(bounds).expandedTo(dlg.minimumSize()));

        auto *root = new QVBoxLayout(&dlg);
        root->setContentsMargins(21, 17, 21, 15);
        root->setSpacing(11);
        auto *header = new QHBoxLayout;
        auto *titles = new QVBoxLayout;
        titles->setSpacing(2);
        titles->addWidget(label(sea ? u"冥歌海墟   /   上下半配置"_s : u"终焉矩阵   /   协议配置"_s, "buffKicker"));
        titles->addWidget(label(sea ? u"全部信物"_s : u"增幅回路"_s, "buffHeading"));
        header->addLayout(titles, 1);
        automatic = action({}, "buffAutomatic", 112);
        automatic->setCheckable(true);
        automatic->setChecked(!CatalogSync::offlineOnly() && draft.value(groupKey).toObject().value("auto_refresh").toBool(true));
        automatic->setToolTip(CatalogSync::offlineOnly() ? u"离线验收不发起网络请求。"_s :
            u"软件启动时统一后台更新一次；面板只读取缓存。"_s);
        automatic->hide(); // Startup is controlled centrally, not by individual plans.
        refresh = action(u"立即更新"_s, "buffRefresh", 108);
        refresh->setToolTip(CatalogSync::offlineOnly() ? u"离线验收不发起网络请求。"_s :
            u"手动从 Encore 更新资料，受限时需稍后再试。"_s);
        header->addWidget(refresh);
        root->addLayout(header);

        auto *scope = new QFrame;
        scope->setObjectName(u"buffScope"_s);
        auto *scopeLayout = new QVBoxLayout(scope);
        scopeLayout->setContentsMargins(12, 9, 12, 9);
        scopeLayout->setSpacing(6);
        auto *switches = new QHBoxLayout;
        switches->setSpacing(8);
        tabs = new QHBoxLayout;
        tabs->setSpacing(6);
        switches->addLayout(tabs);
        protocolMenu = new classic::PopupComboBox;
        protocolMenu->setObjectName(u"buffProtocol"_s);
        protocolMenu->setFixedSize(160,36);
        switches->addWidget(protocolMenu);
        switches->addStretch();
        team = new classic::PopupComboBox;
        team->setObjectName(u"buffTeam"_s);
        team->setFixedSize(135, 36);
        for (const auto &t : scopes) {
            if (!t.key.isEmpty() && !t.label.isEmpty() && team->findData(t.key) < 0)
                team->addItem(t.label, t.key);
        }
        if (team->count() == 0) team->addItem(sea ? u"默认方案"_s : u"当前队伍"_s, u"default"_s);
        team->setCurrentIndex(qMax(0, team->findData(initial)));
        team->setVisible(team->count() > 1);
        switches->addWidget(team);
        phase = new classic::PopupComboBox;
        phase->setObjectName(u"buffPhase"_s);
        phase->setFixedSize(155,36);
        phase->setVisible(!sea);
        switches->addWidget(phase);
        if (sea) switches->addWidget(label(u"上下半各选 1 件"_s, "buffCaption"));
        scopeLayout->addLayout(switches);
        auto *sources = new QHBoxLayout;
        status = label({}, "buffStatus");
        status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        sources->addWidget(status,1);
        auto *source = label(u"第三方资料  ·  Encore"_s,"buffSource");
        source->setToolTip(sea ? u"https://www.encore.moe/whiwa?lang=zh-Hans"_s :
                                 u"https://www.encore.moe/dpmatrix?lang=zh-Hans"_s);
        sources->addWidget(source);
        scopeLayout->addLayout(sources);
        root->addWidget(scope);

        stack = new QStackedWidget;
        empty = label({}, "buffEmpty");
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        stack->addWidget(empty);
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setFrameShape(QFrame::NoFrame);
        auto *cards = new QWidget;
        cards->setObjectName(u"buffGrid"_s);
        grid = new QGridLayout(cards);
        grid->setContentsMargins(0,0,0,0);
        grid->setHorizontalSpacing(11);
        grid->setVerticalSpacing(10);
        grid->setColumnStretch(0,1);
        grid->setColumnStretch(1,1);
        scroll->setWidget(cards);
        stack->addWidget(scroll);
        root->addWidget(stack,1);

        auto *plan = new QFrame;
        plan->setObjectName(u"buffPlan"_s);
        auto *bar = new QHBoxLayout(plan);
        bar->setContentsMargins(14,9,12,9);
        auto *summary = new QVBoxLayout;
        summary->setSpacing(2);
        selected = label({}, "buffSelected");
        hint = label({}, "buffCaption");
        for (auto *l : {selected, hint}) {
            l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            summary->addWidget(l);
        }
        bar->addLayout(summary,1);
        verify = action(u"已核对游戏"_s, "buffVerify", 110);
        verify->setCheckable(true);
        verify->setToolTip(u"仅核对当前页面的资料；不会改变来源状态或游戏顺位。"_s);
        bar->addWidget(verify);
        clear = action(u"取消选择"_s, "buffClear", 98);
        bar->addWidget(clear);
        root->addWidget(plan);

        auto *actions = new QHBoxLayout;
        notice = label({}, "buffNotice");
        notice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        actions->addWidget(notice,1);
        auto *cancel = action(u"返回"_s, "buffCancel", 88);
        actions->addWidget(cancel);
        apply = action(u"应用到方案"_s, "buffApply", 137);
        actions->addWidget(apply);
        root->addLayout(actions);

        timer.setInterval(60000);
        connect(&timer,&QTimer::timeout,this,[this] { tick(); });
        connect(&sync,&CatalogSync::changed,this,[this] { render(); });
        connect(&sync,&CatalogSync::iconsChanged,this,[this] { showIcons(); });
        connect(team,&QComboBox::currentIndexChanged,this,[this] { displayDraft(); });
        connect(protocolMenu,&QComboBox::activated,this,[this](int i) {
            chooseProtocol(protocolMenu->itemData(i).toInt());
        });
        connect(phase,&QComboBox::activated,this,[this](int i) {
            const auto selectedPhase = phase->itemData(i).toInt();
            if (selectedPhase > 0) sync.refresh(selectedPhase);
            else render();
        });
        connect(refresh,&QPushButton::clicked,this,[this] { sync.refresh(); });
        connect(automatic,&QPushButton::toggled,this,[this](bool on) {
            auto section = draft[groupKey].toObject();
            section["auto_refresh"] = on;
            draft[groupKey] = section;
            render();
        });
        connect(clear,&QPushButton::clicked,this,[this] { updateDraft({}); });
        connect(verify,&QPushButton::toggled,this,[this] { displayDraft(); });
        connect(cancel,&QPushButton::clicked,&dlg,&QDialog::reject);
        connect(apply,&QPushButton::clicked,&dlg,&QDialog::accept);
        render();
    }
    void tick() {
        sync.checkAge();
        displayDraft();
    }
    const Protocol *protocol() const {
        for (const auto &p : sync.catalog().protocols)
            if (p.id == protocolId) return &p;
        return nullptr;
    }
    void chooseProtocol(int id) {
        protocolId = id;
        if (const auto *selectedGroup = protocol()) {
            preferred = selectedGroup->name;
            resolvedCycle = sync.catalog().cycle;
        }
        render();
    }
    QString assignment() const {
        const QString target = sea ? (side ? u"lower"_s : u"upper"_s) : QString::number(protocolId);
        return team->currentData().toString() + u'/' + target;
    }
    QJsonArray references() const {
        return draft[groupKey].toObject()["choices"].toObject()[assignment()].toArray();
    }
    void updateDraft(const QJsonArray &values) {
        auto section = draft[groupKey].toObject();
        auto map = section["choices"].toObject();
        if (values.isEmpty()) map.remove(assignment());
        else map[assignment()] = values;
        section["choices"] = map;
        draft[groupKey] = section;
        touched = true;
        displayDraft();
    }
    void toggle(const Card &card) {
        sync.checkAge();
        const auto *group = protocol();
        if (!group || !editable()) { displayDraft(); return; }
        const int maxCount = sea ? 1 : group->choiceCount;
        QJsonArray chosen;
        bool wasSelected = false;
        for (const auto &value : references()) {
            auto ref = value.toObject();
            if (ref["key"].toString() == card.key && ref["revision"].toString() == revision(card)) {
                wasSelected = true;
                continue;
            }
            // Expired records are retained until the player explicitly replaces this one scope.
            for (const auto &b : group->cards)
                if (b.key == ref["key"].toString() && revision(b) == ref["revision"].toString())
                    chosen.append(ref);
        }
        if (!wasSelected) {
            if (maxCount == 1) chosen = {};
            if (chosen.size() >= maxCount) return;
            chosen.append(QJsonObject{{"key", card.key}, {"name", card.name}, {"revision", revision(card)}});
        }
        updateDraft(chosen);
    }
    bool needsCheck() const {
        const auto &c = sync.catalog();
        return c.state == State::NeedsConfirmation ||
            (c.state == State::CachedReference && c.checkedAt.secsTo(QDateTime::currentDateTimeUtc()) > 6 * 3600);
    }
    bool editable() const {
        const auto &c = sync.catalog();
        return c.valid() && c.state != State::Expired && (!needsCheck() || verify->isChecked());
    }
    void showIcons() {
        for (auto *button : buttons) {
            button->iconImage = sync.icon(button->card);
            button->update();
        }
    }
    void showTabs() {
        QList<QString> names;
        const auto &groups = sync.catalog().protocols;
        if (sea) names = {u"上半场"_s, u"下半场"_s};
        else for (const auto &group : groups) names.append(group.name);
        if (names.isEmpty()) names.append(u"等待阶段"_s);
        protocolMenu->setVisible(names.size() > 2);
        if (names.size() > 2) {
            protocolMenu->clear();
            for (const auto &group : groups) protocolMenu->addItem(group.name,group.id);
            protocolMenu->setCurrentIndex(protocolMenu->findData(protocolId));
            names.clear();
        }
        while (tabButtons.size() > names.size()) delete tabButtons.takeLast();
        for (int i = 0; i < names.size(); ++i) {
            if (i >= tabButtons.size()) {
                auto *button = action({}, "buffTab", 114);
                button->setObjectName(u"buffTab%1"_s.arg(i));
                button->setCheckable(true);
                connect(button,&QPushButton::clicked,this,[this,i] {
                    if (sea) { side = i; render(); }
                    else if (i < sync.catalog().protocols.size()) chooseProtocol(sync.catalog().protocols.at(i).id);
                });
                tabs->addWidget(button);
                tabButtons.append(button);
            }
            auto *tab = tabButtons.at(i);
            tab->setText(tab->fontMetrics().elidedText(names[i], Qt::ElideRight, 92).replace(u'&', u"&&"_s));
            tab->setEnabled(sea || !groups.isEmpty());
            tab->setChecked(sea ? side == i : i < groups.size() && protocolId == groups[i].id);
        }
    }
    void displayDraft() {
        const auto &c = sync.catalog();
        const auto *group = protocol();
        const auto refs = references();
        QStringList live, outdated;
        for (auto *button : buttons) button->setChecked(false);
        for (const auto &r : refs) {
            const auto ref = r.toObject();
            bool found = false;
            for (auto *button : buttons) {
                const auto &b = button->card;
                if (b.key == ref["key"].toString() && revision(b) == ref["revision"].toString()) {
                    button->setChecked(true);
                    live.append(b.name);
                    found = true;
                    break;
                }
            }
            if (!found) outdated.append(ref["name"].toString().left(96));
        }
        const int cap = sea ? 1 : (group ? group->choiceCount : 0);
        const auto context = sea ? (side == 0 ? u"上半场"_s : u"下半场"_s) : team->currentText();
        const auto title = live.isEmpty() ? (outdated.isEmpty() ? u"未选择"_s : u"原记录待核对"_s)
                                          : live.join(u"、"_s);
        line(selected, context + u"   ·   "_s + title);
        const bool manual = needsCheck();
        verify->setVisible(manual);
        clear->setEnabled(!refs.isEmpty());
        for (auto *button : buttons)
            button->setEnabled(editable() && (cap == 1 || live.size() < cap || button->isChecked()));
        if (!outdated.isEmpty())
            line(hint, u"原记录：%1。期次或效果有变化，未自动替换。"_s.arg(outdated.join(u"、"_s)));
        else if (c.state == State::Expired) line(hint, u"该期资料已过期，仅供回看。"_s);
        else if (manual && !verify->isChecked()) line(hint, u"先核对游戏内期次和效果，再勾选右侧按钮。"_s);
        else if (sea)
            line(hint,u"含常驻与轮换资料。能否使用以游戏为准；按队排序请开启「按层挑战」。"_s);
        else line(hint, group ? u"%1   ·   已选 %2 / %3   ·   各队、各协议单独保存"_s.arg(group->name).arg(live.size()).arg(cap)
                              : u"选择游戏内对应阶段后查看回路。"_s);
        line(notice, sync.message().isEmpty() ? u"仅记录方案，不自动点击游戏选项。"_s : sync.message());
        apply->setEnabled(!touched || !sync.busy());
    }
    void render() {
        const auto &c = sync.catalog();
        if (!preferred.isEmpty() && !c.protocols.isEmpty()) {
            // Level IDs and their order change across phases. Follow the visible protocol
            // name only when unique; a missing or ambiguous match needs an explicit click.
            if (resolvedCycle != c.cycle || !protocol() || protocol()->name != preferred) {
                protocolId = -1;
                for (const auto &p : c.protocols) {
                    if (p.name != preferred) continue;
                    if (protocolId != -1) { protocolId = -1; break; }
                    protocolId = p.id;
                }
                resolvedCycle = c.cycle;
            }
        } else if (protocolId != -1 && !protocol()) {
            protocolId = c.protocols.isEmpty() ? 0 : c.protocols.front().id;
        }
        showTabs();
        const auto *group = protocol();
        {
            QSignalBlocker lock(phase);
            phase->clear();
            phase->addItem(u"选择阶段"_s,0);
            for (const auto &item : sync.phases()) phase->addItem(item.label,item.id);
            phase->setCurrentIndex(qMax(0,phase->findData(c.cycle)));
        }
        const bool online = !CatalogSync::offlineOnly();
        automatic->setEnabled(online);
        phase->setEnabled(online && !sync.busy() && phase->count() > 1);
        refresh->setEnabled(online && !sync.busy());
        refresh->setText(sync.busy() ? u"更新中…"_s : u"立即更新"_s);
        automatic->setText(!online ? u"离线验收"_s : automatic->isChecked() ? u"自动更新 开"_s : u"自动更新 关"_s);
        QString text;
        if (c.valid()) {
            const auto stamp = c.checkedAt.toOffsetFromUtc(8*3600).toString(u"MM.dd HH:mm"_s);
            QString state;
            switch (c.state) {
            case State::NetworkReference: state = u"已同步"_s; break;
            case State::CachedReference: state = u"本地缓存"_s; break;
            case State::NeedsConfirmation: state = u"期次待核对"_s; break;
            case State::Expired: state = u"已过期"_s; break;
            case State::Invalid: break;
            }
            const auto cycle = sea ? u"第 %1 期  ·  %2 至 %3"_s.arg(c.cycle).arg(
                c.startsOn.toString(u"MM.dd"_s), c.finishesOn.toString(u"MM.dd"_s)) : c.label;
            text = u"国服  ·  %1   /   %2  %3"_s.arg(cycle,state,stamp);
            if(group) {
                if(sea){
                    const auto count=std::count_if(group->cards.cbegin(),group->cards.cend(),[](const Card &b){return b.permanent;});
                    text=u"%1 件（轮换 %2 + 常驻 %3） · "_s.arg(group->cards.size()).arg(group->cards.size()-count).arg(count)+text;
                }else text=u"%1 张选 %2 · "_s.arg(group->cards.size()).arg(group->choiceCount)+text;
            }
        } else text = sync.busy() ? u"正在同步国服资料…"_s : u"尚无可用资料"_s;
        line(status,text);

        const auto stamp = QByteArray::number(c.checkedAt.toMSecsSinceEpoch()) + ':' +
                           QByteArray::number(c.cycle) + ':' + QByteArray::number(protocolId);
        if (drawn != stamp) {
            drawn = stamp;
            for (auto *button : buttons) delete button;
            buttons.clear();
            if (group) {
                int i = 0;
                for (const auto &card : group->cards) {
                    auto *button = new Choice(card);
                    connect(button,&QAbstractButton::clicked,this,[this,button] { toggle(button->card); });
                    grid->addWidget(button,i/2,i%2);
                    buttons.append(button);
                    ++i;
                }
            }
            verify->setChecked(false);
        }
        if (!group) {
            const auto message = sync.busy() ? u"正在读取本期增益…"_s :
                !sea && protocolId == -1 ? u"当前资料未匹配游戏协议，请在上方选择要核对的协议。"_s :
                !sea && phase->count()>1 ? u"请在上方选择与你游戏内一致的阶段。"_s :
                !online ? u"离线验收模式没有可用的本地资料，已停用网络请求。"_s :
                u"还没有本地缓存。点击「立即更新」获取资料。\n未联网不会改动原有配置。"_s;
            empty->setText(message);
        }
        stack->setCurrentIndex(group ? 1 : 0);
        showIcons();
        displayDraft();
    }
};

BuffPicker::BuffPicker(Challenge game, const QString &profileDir, const QJsonObject &savedReferences,
                       const QList<TeamScope> &teams, const QString &initialTeam,
                       QWidget *parent, QNetworkAccessManager *testTransport)
    : QDialog(parent), d(std::make_unique<Impl>(*this, game, profileDir, savedReferences, teams,
                                               initialTeam, testTransport)) {}
BuffPicker::~BuffPicker() = default;
void BuffPicker::preferProtocol(const QString &name) {
    if (!d->sea) {
        d->preferred = name;
        d->resolvedCycle = 0;
        d->render();
    }
}
QJsonObject BuffPicker::resultDraft() const { return result() == Accepted ? d->draft : d->previous; }
void BuffPicker::showEvent(QShowEvent *event) {
    QDialog::showEvent(event);
    d->timer.start();
    d->tick();
    QTimer::singleShot(0, d.get(), [this] { d->render(); });
}
void BuffPicker::hideEvent(QHideEvent *event) {
    d->timer.stop();
    QDialog::hideEvent(event);
}
} // namespace okww::seasonal
