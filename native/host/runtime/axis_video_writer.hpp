#pragma once

#include <QFuture>
#include <QImage>
#include <QString>
#include <QStringList>
#include <memory>

namespace okww::runtime {
class AxisVideoWriter {
    struct State;
    std::shared_ptr<State> state_;
    QFuture<bool> encoded_;
    QString data_, next_;
    int offered_=-1;
    quint64 version_=0;
  public:
    static constexpr int Fps=12, MaxSeconds=480;
    static constexpr qint64 MaxBytes=96LL*1024*1024;
    explicit AxisVideoWriter(const QString &data);
    ~AxisVideoWriter();
    void offer(double elapsed,quint64 version,const QImage &frame);
    bool finish(const QString &run, double seconds);
    static QString latestRun(const QString &data);
    static QString clip(const QString &data, const QString &run, bool *saved=nullptr);
    static bool save(const QString &data, const QString &run);
    static QStringList savedRuns(const QString &data);
};
} // namespace okww::runtime


