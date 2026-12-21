#pragma once
#include "control_theme.hpp"

#include "runtime/endgame_plan.hpp"
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>

namespace okww::aurora {
// A floor is a cursor into one of two squad fields, never a third source of
// roster data. Keep the four hit targets alive while draft previews repaint.
class TowerFloorStrip final : public QWidget {
    using Plan = runtime::raid::Plan;
    class Floor final : public QToolButton {
        const int number_;
        bool first_ = false, noted_ = false, pending_ = false;
      public:
        explicit Floor(int number) : number_(number) {
            setObjectName(QString("middleTowerFloor%1").arg(number));
            setCheckable(true); setFocusPolicy(Qt::StrongFocus);
            setCursor(Qt::PointingHandCursor);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }
        QSize minimumSizeHint() const override { return {44, 34}; }
        QSize sizeHint() const override { return {82, 34}; }
        void display(const Plan &plan, bool pending) {
            const int floor = number_ - 1;
            first_ = plan.useUpper(1, floor, true);
            const auto name = first_ ? QString("第一队") : QString("第二队");
            const auto &note = plan.effects[4 + floor];
            pending_ = pending;
            noted_ = !note.isEmpty();
            setText(QString("%1 层 · %2").arg(number_).arg(name));
            setProperty("teamField", plan.field(1, floor, true));
            setProperty("floorCost", runtime::raid::cost(1, floor));
            const auto hint = QString("中塔第 %1 层 · %2%3 · 每人 %4 点\n编辑本队将同时影响第 %5 层\n本层备注：%6")
                .arg(number_).arg(name).arg(pending ? "（草稿）" : "")
                .arg(runtime::raid::cost(1, floor)).arg(plan.floors(1, first_, true))
                .arg(noted_ ? note : QString("未填写"));
            setAccessibleName(hint);
            setToolTip(hint.toHtmlEscaped().replace('\n', "<br>").prepend("<qt>").append("</qt>"));
            update();
        }
      protected:
        void paintEvent(QPaintEvent *) override {
            QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
            const bool dark = palette().window().color().lightness() < 128;
            const QColor accent = dark ? QColor(first_ ? "#81dce8" : "#c9a6ff")
                                       : QColor(first_ ? "#13748d" : "#7248bf");
            const auto box = QRectF(rect()).adjusted(1, 1, -1, -1);
            const auto bg=isChecked()?QColor(dark ? (first_ ? "#254b66" : "#513b7a")
                                                  : (first_ ? "#cceef8" : "#e4d7ff"))
                                     :QColor(dark?"#252b41":"#f2f3fc");
            p.setPen(Qt::NoPen);
            p.setBrush(isChecked()?bg:controls::plate(*this));
            p.drawRoundedRect(box, 7, 7);
            QFont f = p.font(); f.setPixelSize(12); f.setBold(true); p.setFont(f);
            p.setPen(dark ? QColor("#f2f4ff") : QColor("#2a3047"));
            const bool wide = width() >= 79;
            p.drawText(wide ? QRect(3, 0, 32, height()) : QRect(2, 1, width()-4, 16),
                       Qt::AlignCenter, QString("%1 层").arg(number_));
            f.setPixelSize(wide ? 12 : 11); f.setBold(isChecked()); p.setFont(f); p.setPen(accent);
            p.drawText(wide ? QRect(34, 0, width()-39, height()) : QRect(2, 16, width()-4, 16),
                       Qt::AlignCenter, first_ ? QString("第一队") : QString("第二队"));
            if (noted_ || pending_) {
                p.setPen(Qt::NoPen); p.setBrush(pending_ ? QColor("#efbf74") : accent);
                p.drawEllipse(QPointF(width()-6, 6), 2, 2);
            }
        }
    };

    std::array<Floor *,4> cards_{};
    QButtonGroup *group_;
    QPushButton *edit_;
  public:
    TowerFloorStrip() : group_(new QButtonGroup(this)), edit_(new QPushButton("换层 / 备注")) {
        setObjectName("middleTowerFloors");
        setAccessibleName("中塔楼层选择");
        auto line = new QHBoxLayout(this); line->setContentsMargins(0,0,0,0); line->setSpacing(4);
        for (int i = 0; i < 4; ++i) {
            auto card = new Floor(i+1);
            cards_[i] = card; group_->addButton(card, i); line->addWidget(card, 1);
        }
        edit_->setObjectName("middleTowerEdit"); edit_->setProperty("chip", true);
        edit_->setFixedSize(84,30); edit_->setCursor(Qt::PointingHandCursor);
        line->addWidget(edit_);
        setFixedHeight(34);
    }
    QButtonGroup *buttons() const { return group_; }
    QPushButton *editor() const { return edit_; }
    int floor() const { return group_->checkedId(); }

    void showPlan(const Plan &plan, bool first, bool draftFirst, bool draftSecond) {
        // Keep a floor selected when it belongs to the chosen squad. A change
        // via the squad selector moves to that squad's first applicable floor.
        const int previous = floor();
        bool followTeam = previous < 0 || plan.useUpper(1, previous, true) != first;
        for (int i = 0; i < 4; ++i) {
            const bool owner = plan.useUpper(1, i, true);
            cards_[i]->display(plan, owner ? draftFirst : draftSecond);
            if (followTeam && owner == first) {
                cards_[i]->setChecked(true);
                followTeam = false;
            }
        }
        const auto title = QString("中塔第 %1 层 · 交换楼层或修改本层备注").arg(floor()+1);
        edit_->setAccessibleName(title);
        edit_->setToolTip(title + "。交换只改变楼层归属，不交换备注或保存队伍草稿。");
    }

    QString summary(const Plan &plan) const {
        const int current = floor();
        if (!plan.error.isEmpty()) return plan.error + " · 请在「楼层与体力」中修复，当前显示默认分层。";
        if (current < 0) return {};
        const bool first = plan.useUpper(1, current, true);
        auto result = QString("中塔第 %1 层 · 每人 %2 点 · 编辑%3影响第 %4 层（共 %5 点）")
            .arg(current+1).arg(runtime::raid::cost(1, current)).arg(first ? "第一队" : "第二队")
            .arg(plan.floors(1, first, true)).arg(plan.teamCost(1, first, true));
        const auto &note = plan.effects[4 + current];
        return result + (note.isEmpty() ? QString(" · 三塔共用 10 点") : " · 备注：" + fontMetrics().elidedText(note, Qt::ElideRight, 275));
    }
};
} // namespace okww::aurora
