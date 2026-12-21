#pragma once
#include <QAbstractButton>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QString>

namespace okww::device_ui {
struct ThreadState {
    bool closing, stopping, preparing, awaiting, busy, changingTeam, recovering, active, connected, queueOwned;
    [[nodiscard]] bool canLaunch() const {
        return !(closing || stopping || preparing || awaiting || busy || changingTeam || recovering || active || queueOwned);
    }
    [[nodiscard]] QString description() const {
        if (closing) return QStringLiteral("正在退出");
        if (stopping) return QStringLiteral("正在停止");
        if (awaiting) return QStringLiteral("等待引擎确认");
        if (preparing) return QStringLiteral("正在准备设备");
        if (queueOwned) return QStringLiteral("任务队列执行中");
        if (recovering) return QStringLiteral("等待任务重试");
        if (changingTeam) return QStringLiteral("正在切换队伍");
        if (busy) return QStringLiteral("设备操作中");
        if (active) return QStringLiteral("实时任务运行中");
        if (connected) return QStringLiteral("已连接 · 线程暂停");
        return QStringLiteral("线程未启动");
    }
    [[nodiscard]] QString hint() const {
        if (queueOwned) return QStringLiteral("任务队列正在管理执行。请先停止队列并等候任务结束。");
        if (!canLaunch()) return description() + QStringLiteral("，请勿重复启动。");
        if (connected)
            return QStringLiteral("复用已连接的设备并启动已开启的实时任务。配置变更时会重新校验连接，不启动副本或队列。");
        return QStringLiteral("校验当前配置、连接设备并启动已开启的实时任务。不启动副本或队列。");
    }
};

// A stable slot keeps adjacent actions in the same position during transitions.
// Use the original connection and execution paths, never a parallel worker.
inline void reserve(QPushButton *button, int width) {
    button->setFixedSize(width, 34);
    auto policy = button->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    button->setSizePolicy(policy);
}
inline void reflect(QPushButton *button, const ThreadState &state) {
    button->setEnabled(state.canLaunch());
    button->setToolTip(state.hint());
    button->setAccessibleDescription(state.hint());
    button->setProperty("threadRunning", state.active && !state.stopping);
    button->setProperty("threadStarting", state.preparing || state.awaiting);
}
} // namespace okww::device_ui
