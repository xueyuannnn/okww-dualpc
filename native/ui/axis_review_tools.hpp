#pragma once
#include "runtime/axis_feedback.hpp"
#include "classic_ui.hpp"
#include <QtWidgets>

namespace okww::axis {

inline QString describeEvent(const QJsonObject &event, const QString &typeLabel) {
    const auto type = event["type"].toString();
    const auto signal = [](const QJsonValue &v) {
        return v.isBool() ? (v.toBool() ? QString("是") : QString("否")) : QString("未知");
    };
    if (type == "screen_read") {
        if (!event["valid"].toBool()) return "读屏 · 帧无效，不作判断";
        QStringList values;
        if (event["slot"].toInt()) values << QString("%1 号位").arg(event["slot"].toInt());
        else values << ("队伍可见：" + signal(event["hud"]));
        if (event.contains("locked")) values << ("锁定：" + signal(event["locked"]));
        if (event.contains("health")) values << ("血条：" + signal(event["health"]));
        if (event.contains("concerto"))
            values << ("协奏：" + (event["concerto"].isDouble() ?
                       QString::number(event["concerto"].toDouble() * 100., 'f', 1) + "%" : QString("未知")));
        const auto skills = event["skills"].toArray();
        const QStringList names{"共鸣", "声骸", "解放", "额外"};
        for (int i = 0; i < skills.size() && i < names.size(); ++i)
            values << names[i] + "可用：" + signal(skills[i]);
        return "读屏 · " + values.join("  ");
    }
    if (type == "lap_start") return QString("第 %1 圈 · 从 %2 号位开始").arg(event["lap"].toInt()).arg(event["anchor"].toInt());
    if (type == "lap_end") return QString("第 %1 圈 · %2").arg(event["lap"].toInt())
        .arg(event["returned"].toBool() ? "已回到起点" : "本段结束，未闭环");
    if (type == "segment_start") return QString("第 %1 圈 · %2 号位执行").arg(event["lap"].toInt()).arg(event["slot"].toInt());
    if (type == "segment_end") return event["completed"].toBool() ? "角色片段返回" : "角色片段提前结束";
    if (type == "log" || type == "error" || type == "interrupt" || type == "timeout")
        return typeLabel + " · " + event["message"].toString(event["reason"].toString("原文未提供")).left(512);
    if (type == "frame_evidence") return QString("原图 %1 · 第 %2 帧").arg(event["picture"].toInt()).arg(event["frame"].toString());
    if (type == "switch") {
        const auto source = event["source"].toString();
        const auto label = source == "native" ? "内置确认" : source == "workshop" ? "工坊确认" :
                           source == "hud_pair" ? "连续两帧" : "旧记录";
        return QString("切入 %1 号位 · %2").arg(event["to"].toInt()).arg(label);
    }
    if (type == "challenge_result") return event["success"].toBool() ? "结算 · 成功" : "结算 · 失败";
    if (type == "wheel_input") return QString("滚轮 · %1").arg(event["steps"].toInt());
    if (type == "skill_input" || type == "key_input" || type == "mouse_input") {
        const auto action = event["down"].isBool() ? (event["down"].toBool() ? " 按下" : " 松开") : "";
        return typeLabel + " · " + event["key"].toString(event["button"].toString()).left(32) + action;
    }
    return typeLabel.left(96);
}

inline bool configureRecording(QWidget *owner, const QString &dataDir) {
    const auto opts = runtime::AxisRunRecorder::options(dataDir);
    QDialog dialog(owner);
    dialog.setObjectName("axisOptionsDialog");
    dialog.setWindowTitle("跑轴记录设置");
    dialog.setMinimumWidth(432);
    auto box = new QVBoxLayout(&dialog);
    box->setContentsMargins(22,18,22,18); box->setSpacing(12);
    auto enabled = new QCheckBox("记录本软件发出的按键、切人、读屏与战斗日志");
    enabled->setObjectName("axisRecordEnabled");
    enabled->setChecked(opts.enabled);
    auto photos = new QCheckBox("保存采集卡原图（可能含游戏 UID）");
    photos->setObjectName("axisRecordFrames");
    photos->setChecked(opts.evidence);
    photos->setEnabled(opts.enabled);
    QObject::connect(enabled, &QCheckBox::toggled, photos, [photos](bool on) {
        if (!on) photos->setChecked(false);
        photos->setEnabled(on);
    });
    box->addWidget(enabled);
    box->addWidget(photos);
    auto info = new QLabel("下次战斗生效。只保存在本机 logs/axis_runs/，保留最近 100 局。\n"
                            "不监听键盘，不记录文本输入。仅在采集卡识别到队伍和战斗\n"
                            "目标时留图，每局最多 6 张、24 MiB，不保存桌面或浏览器画面。\n"
                            "圈次按执行角色返回首位分段，不代表已通关。");
    info->setProperty("caption", true);
    box->addWidget(info);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Save);
    buttons->button(QDialogButtonBox::Save)->setObjectName("axisSaveOptions");
    buttons->button(QDialogButtonBox::Save)->setText("保存设置");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (runtime::AxisRunRecorder::saveOptions(dataDir, {enabled->isChecked(), photos->isChecked(), opts.video}))
            dialog.accept();
        else QMessageBox::warning(&dialog, "保存失败", "请检查数据目录写入权限。");
    });
    box->addWidget(buttons);
    return dialog.exec() == QDialog::Accepted;
}

inline void exportFeedback(QWidget *owner, QPushButton *source, const QString &dir, const QJsonObject &run) {
    if (run.isEmpty()) return;
    const auto count = run["picture_count"].toInt();
    const bool canAttach = !run["_temporary"].toBool() && count > 0;
    const bool isolated = qApp->property("offlineReview").toBool();
    const auto testTarget = qApp->property("reviewAxisFeedback").toString();
    if (isolated && testTarget.isEmpty()) {
        qApp->setProperty("reviewAction", "axisFeedback");
        return;
    }
    QDialog dialog(owner);
    dialog.setWindowTitle("导出跑轴反馈包");
    dialog.setObjectName("axisFeedbackDialog");
    auto box = new QVBoxLayout(&dialog);
    box->setContentsMargins(22,18,22,18); box->setSpacing(12);
    box->addWidget(new QLabel("仅在本机生成 ZIP，不会上传。\n"
                              "包含按键、圈次、读屏和异常时间点；移除路径、队名、\n"
                              "角色名及日志原文，不包含配置文件和关联录像。"));
    auto photos = new QCheckBox(canAttach ?
        QString("附上 %1 张原始画面（可能含 UID 等个人信息）").arg(count) : "本局无可附加的本机原图");
    photos->setObjectName("axisFeedbackFrames");
    photos->setChecked(false); photos->setEnabled(canAttach);
    box->addWidget(photos);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Save);
    buttons->button(QDialogButtonBox::Save)->setObjectName("axisFeedbackSave");
    buttons->button(QDialogButtonBox::Save)->setText("选择位置");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    box->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    auto path = isolated ? testTarget :
        QFileDialog::getSaveFileName(owner, "保存跑轴反馈包",
            "OKWW-axis-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".zip", "反馈包 (*.zip)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".zip";
    QString error;
    const bool ok = runtime::exportAxisFeedback(dir, run, path, photos->isChecked(), error);
    source->setProperty("axisFeedbackError", error);
    source->setProperty("axisFeedbackSaved", ok);
    if (isolated) return;
    if (ok) QMessageBox::information(owner, "已导出反馈包", "仅保存在本机，未上传。\n" + QDir::toNativeSeparators(path));
    else QMessageBox::warning(owner, "导出失败", error);
}

} // namespace okww::axis
