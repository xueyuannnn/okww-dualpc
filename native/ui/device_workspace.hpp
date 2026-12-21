#pragma once
#include "aurora_layout.hpp"
#include "classic_ui.hpp"
#include "nebula.hpp"
#include <QShortcut>
#include <type_traits>

namespace okww::device_ui {
// The source picker and the form share one slot. Opening the drawer does not
// reparent the live editors or shift the preview and connection buttons.
class SourceDrawer final : public QWidget {
    QComboBox *source_;
    QToolButton *trigger_ = new QToolButton;
    QButtonGroup *choices_ = new QButtonGroup(this);
    QStackedWidget *body_ = new QStackedWidget;

  public:
    SourceDrawer(QComboBox *source, QWidget *form) : source_(source) {
        auto column = aurora::box(this, 0, 10);
        auto header = aurora::row(6);
        auto title = aurora::label("连接方式", "detailTitle");
        title->setMinimumWidth(76);
        title->setBuddy(trigger_);
        header->addWidget(title);
        trigger_->setObjectName("hubSourceToggle");
        trigger_->setAccessibleDescription("选择连接方式，按 Esc 返回");
        trigger_->setCheckable(true);
        trigger_->setArrowType(Qt::DownArrow);
        trigger_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        trigger_->setCursor(Qt::PointingHandCursor);
        trigger_->setFixedHeight(34);
        trigger_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        header->addWidget(trigger_, 1);
        column->addLayout(header);
        body_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        body_->setMinimumHeight(163);
        column->addWidget(body_, 1);
        body_->addWidget(form);
        auto menu = new QWidget;
        auto list = aurora::box(menu, 0, 8);
        auto drawer = aurora::scroll(menu);
        drawer->setObjectName("hubSourceDrawer");
        drawer->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        body_->addWidget(drawer);
        // Keep the previous visual order, independent of the saved selection.
        QStringList order{"card", "DXGI_REMOTE", "browser", "DXGI_LOCAL"};
        for (int i = 0; i < source_->count(); ++i) {
            const auto id = source_->itemData(i).toString();
            if (!order.contains(id)) order.append(id);
        }
        for (const auto &id : order) {
            const int i = source_->findData(id);
            if (i < 0) continue;
            auto option = new QToolButton;
            option->setObjectName("hubSource-" + id);
            option->setProperty("teamSegment", true);
            option->setCheckable(true);
            option->setText(source_->itemText(i));
            option->setAccessibleName(option->text());
            option->setToolButtonStyle(Qt::ToolButtonTextOnly);
            option->setCursor(Qt::PointingHandCursor);
            option->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            option->setFixedHeight(38);
            list->addWidget(option);
            choices_->addButton(option, i);
        }
        list->addWidget(aurora::label("选择后返回设置，不会自动连接。", "caption", true));
        list->addStretch();
        auto escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        escape->setEnabled(false);
        connect(escape, &QShortcut::activated, this, [this] { trigger_->setChecked(false); });
        connect(trigger_, &QToolButton::toggled, this, [this, escape](bool open) {
            trigger_->setArrowType(open ? Qt::UpArrow : Qt::DownArrow);
            body_->setCurrentIndex(open ? 1 : 0);
            escape->setEnabled(open);
            if (!isVisible()) return;
            auto option = choices_->checkedButton();
            if (open && option) option->setFocus(Qt::OtherFocusReason);
            else trigger_->setFocus(Qt::OtherFocusReason);
        });
        connect(choices_, &QButtonGroup::idClicked, this, [this](int i) {
            if (source_->isEnabled()) source_->setCurrentIndex(i);
            sync();
            trigger_->setChecked(false);
        });
        connect(source_, &QComboBox::currentIndexChanged, this, [this] { sync(); });
        sync();
    }
    void sync() {
        const bool enabled = source_->isEnabled();
        if (!enabled) trigger_->setChecked(false);
        trigger_->setEnabled(enabled);
        if (auto selected = choices_->button(source_->currentIndex())) selected->setChecked(true);
        if (trigger_->text() != source_->currentText()) {
            trigger_->setText(source_->currentText());
            trigger_->setAccessibleName("切换连接方式：" + source_->currentText());
            trigger_->setToolTip("当前：" + source_->currentText() + "。点击切换连接方式。");
        }
    }
  protected:
    void hideEvent(QHideEvent *event) override {
        trigger_->setChecked(false);
        QWidget::hideEvent(event);
    }
};

// Hidden forms must not force extra scrolling in the visible one.
class EditingModes final : public QStackedWidget {
public:
    EditingModes() {
        connect(this,&QStackedWidget::currentChanged,this,[this] { updateGeometry(); });
    }
    QSize sizeHint() const override {
        return currentWidget()?currentWidget()->sizeHint():QStackedWidget::sizeHint();
    }
    QSize minimumSizeHint() const override {
        return currentWidget()?currentWidget()->minimumSizeHint():QStackedWidget::minimumSizeHint();
    }
};
class PreviewHeading final : public QLabel {
public:
    PreviewHeading() : QLabel("实时画面预览与取色诊断") {
        setObjectName("detailTitle"); setToolTip(text());
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
protected:
    void resizeEvent(QResizeEvent *event) override {
        QLabel::resizeEvent(event);
        setText(width() < fontMetrics().horizontalAdvance(toolTip()) ? "画面预览" : toolTip());
    }
};

// A second view of the original editors, not a second configuration. The
// originals retain validation, mode handling, hardware checks and draft saving.
class EditorLinks final {
    struct Entry { QPointer<QWidget> source, control; };
    QList<Entry> entries_;
    template <class T> static T *numeric(T *original) {
        auto field = new T;
        if constexpr (std::is_same_v<T, QDoubleSpinBox>) field->setDecimals(original->decimals());
        field->setRange(original->minimum(), original->maximum());
        field->setSingleStep(original->singleStep());
        field->setPrefix(original->prefix());
        field->setSuffix(original->suffix());
        field->setSpecialValueText(original->specialValueText());
        field->setValue(original->value());
        field->setKeyboardTracking(original->keyboardTracking());
        QObject::connect(field, &T::valueChanged, original, [=](auto value) {
            if (original->isEnabled()) original->setValue(value);
            if (field->value() != original->value()) {
                QSignalBlocker guard(field);
                field->setValue(original->value());
            }
        });
        QObject::connect(original, &T::valueChanged, field, [=](auto value) {
            if (value == field->value()) return;
            QSignalBlocker guard(field);
            field->setValue(value);
        });
        return field;
    }
    QWidget *add(QWidget *original, QWidget *field) {
        field->setObjectName("deviceMirror-" + original->objectName());
        field->setAccessibleName(original->accessibleName());
        field->setToolTip(original->toolTip());
        field->setEnabled(original->isEnabled());
        field->setMinimumWidth(0);
        field->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        entries_.append(Entry{original,field});
        return field;
    }
public:
    QComboBox *choice(QComboBox *original) {
        auto field = new classic::ComboBox;
        field->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        field->setMinimumContentsLength(3);
        field->setModel(original->model());
        field->setCurrentIndex(original->currentIndex());
        if (original->isEditable()) {
            field->setEditable(true);
            field->setInsertPolicy(QComboBox::NoInsert);
            field->setValidator(original->validator());
            field->setEditText(original->currentText());
            QObject::connect(field, &QComboBox::editTextChanged, original, [=](const QString &text) {
                if (original->isEnabled() && original->currentText() != text) original->setEditText(text);
            });
            QObject::connect(original, &QComboBox::editTextChanged, field, [=](const QString &text) {
                if (field->currentText() == text) return;
                QSignalBlocker guard(field);
                field->setEditText(text);
            });
        }
        // QModel resets during a scan are NOT edits. Only an actual choice can
        // drive the original. Re-read it in case the live backend rejected it.
        QObject::connect(field, &QComboBox::activated, original, [=](int i) {
            if (original->isEnabled()) original->setCurrentIndex(i);
            QSignalBlocker guard(field);
            field->setCurrentIndex(original->currentIndex());
            if (field->isEditable()) field->setEditText(original->currentText());
        });
        QObject::connect(original, &QComboBox::currentIndexChanged, field, [=](int) {
            QSignalBlocker guard(field);
            field->setCurrentIndex(original->currentIndex());
            if (field->isEditable()) field->setEditText(original->currentText());
        });
        add(original,field);
        return field;
    }
    QWidget *scalar(QWidget *original) {
        if (auto n=qobject_cast<QSpinBox *>(original)) return add(n,numeric(n));
        if (auto n=qobject_cast<QDoubleSpinBox *>(original)) return add(n,numeric(n));
        if (auto line=qobject_cast<QLineEdit *>(original)) {
            auto field=new QLineEdit(line->text());
            field->setPlaceholderText(line->placeholderText());
            field->setEchoMode(line->echoMode());
            field->setMaxLength(line->maxLength());
            field->setValidator(line->validator());
            QObject::connect(field,&QLineEdit::textEdited,line,[=](const QString &v){
                if (line->isEnabled()) line->setText(v);
                else field->setText(line->text());
            });
            QObject::connect(line,&QLineEdit::textChanged,field,[=](const QString &v){
                if (field->text()!=v) field->setText(v);
            });
            return add(line,field);
        }
        Q_ASSERT_X(false,"EditorLinks","Unsupported editor type");
        auto unsupported=new QLabel("此字段请在完整参数中编辑");
        unsupported->setEnabled(false);
        return unsupported;
    }
    QCheckBox *toggle(QCheckBox *original,const QString &text) {
        auto field=new aurora::TextSwitch(text);
        field->setChecked(original->isChecked());
        QObject::connect(field,&QCheckBox::clicked,original,[=](bool state) {
            if (original->isEnabled()) original->setChecked(state);
            field->setChecked(original->isChecked());
        });
        QObject::connect(original,&QCheckBox::toggled,field,&QCheckBox::setChecked);
        add(original,field);
        return field;
    }
    void sync() const {
        for (const auto &[source,mirror]:entries_) {
            if (!source || !mirror) continue;
            mirror->setEnabled(source->isEnabled());
            auto field=qobject_cast<QComboBox *>(mirror.data());
            if (!field || field->view()->isVisible()) continue;
            auto original=qobject_cast<QComboBox *>(source.data());
            QSignalBlocker guard(field);
            if (original->currentIndex() != field->currentIndex())
                field->setCurrentIndex(original->currentIndex());
            if (field->isEditable() && field->currentText()!=original->currentText())
                field->setEditText(original->currentText());
        }
    }
};
} // namespace okww::device_ui
