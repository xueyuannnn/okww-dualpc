#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

namespace okww::runtime {
// Queue state is independent of widgets. The execution owner must acknowledge
// completion and the engine becoming idle before dispatching the next item.
class TaskQueue {
  public:
    enum class Status { Waiting, Running, Paused, Completed, Failed, Skipped };
    enum class Prerequisite { Always, PreviousSucceeded, PreviousFailed };
    struct Item {
        QString id, task, title;
        QJsonObject config;
        bool enabled = true;
        Status status = Status::Waiting;
        QString error;
        int repeats = 1, completedRuns = 0;
        Prerequisite prerequisite = Prerequisite::Always;
        int recoveryAttempts = 0;
    };
    const QVector<Item> &items() const { return items_; }
    QString activeId() const { return active_; }
    bool running() const { return running_; }
    bool pausePending() const { return pausePending_; }
    bool waitingForIdle() const { return waitingForIdle_; }
    QString retryingId() const { return retrying_; }
    // Negative keeps the plan policy, zero advances immediately; positive limits retries.
    enum class FailureAction { Ignored, Retry, Finished };
    FailureAction handleFailure(const QString &id, const QString &error, int retryLimit);
    bool continueOnFailure() const { return continueOnFailure_; }
    void setContinueOnFailure(bool value) { continueOnFailure_ = value; }
    QString add(QString task, QString title, QJsonObject config);
    bool remove(const QString &id);
    bool setEnabled(const QString &id, bool enabled);
    bool move(const QString &id, int index);
    bool requeue(const QString &id);
    // Updates this waiting entry only. Never changes the saved dungeon profile.
    bool configureBattleStart(const QString &id,const QString &mode);
    // A saved dungeon snapshot may only replace the same, not-yet-started task.
    bool replaceSnapshot(const QString &id,const QString &task,QJsonObject snapshot);
    bool configure(const QString &id, int repeats, Prerequisite prerequisite);
    void clearWaiting();
    bool begin();
    void requestPause();
    bool resume();
    const Item *dispatch();
    bool started(const QString &id);
    bool finished(const QString &id, Status status, QString error = {});
    bool interrupted(const QString &id, QString reason);
    bool failWhileSettling(QString reason);
    void engineIdle();
    void stopWhenIdle();
    QJsonObject toJson() const;
    bool restore(const QJsonObject &data, QString *error = nullptr);
    static QString statusName(Status status);
  private:
    QVector<Item> items_;
    QString active_, settling_, retrying_;
    bool running_ = false, pausePending_ = false, waitingForIdle_ = false, continueOnFailure_ = false;
    int find(const QString &id) const;
    bool settle(const QString &id, Status status, QString error, bool advanceOnFailure);
};
} // namespace okww::runtime
