#pragma once
#include "execution.hpp"
#include <array>
#include <optional>

namespace okww::runtime {
using InputTransport = std::function<QJsonObject(QJsonObject)>;
class Input {
    Config config_;
    QSize rawSize_;
    InputTransport transport_;
    Execution &execution_;
    QSet<int> keys_;
    QSet<QString> buttons_;
    std::optional<QPointF> position_;
    bool absolute_;
    double positionReadyAt_ = -1;
    QString gameEntryWindow_;
    friend struct InputContractAccess;
    friend class CombatSession;
    // Scoped to a combat execution, never physical keys or text entry.
    using TransportObserver = std::function<void(const QJsonObject &)>;
    TransportObserver combatObserver_;
    QJsonObject deliver(const QJsonObject &command);
    struct RustRequest {
        QJsonObject command;
        QString key, text;
        std::optional<QPointF> point;
        QPointF to;
    };
    std::array<double, 3> rustInput(int method, std::initializer_list<double> args, RustRequest request,
                                    QJsonObject *reply = nullptr);
    void send(QJsonObject command);
    QJsonObject transmit(QJsonObject command);
    void counts(int x, int y, bool precise);
    void settlePosition();

  public:
    Input(Config config, QSize rawSize, bool absolute, InputTransport transport, Execution &execution)
        : config_(std::move(config)), rawSize_(rawSize), transport_(std::move(transport)),
          execution_(execution), absolute_(absolute) {}
    ~Input() { release(); }
    static int keyCode(QString key);
    std::function<void(QString)> recovery;
    QJsonObject workshopCommand(QJsonObject command);
    QPoint screenPoint(QPointF point) const;
    void keyDown(QString key);
    void keyUp(QString key);
    void key(QString key, double seconds = .02);
    void buttonDown(QString button = "left");
    void buttonUp(QString button = "left");
    void click(std::optional<QPointF> point = {}, double seconds = .05, QString button = "left");
    void taskClick(QPointF point, const QString &gameEntryWindow = {});
    void move(QPointF point);
    void relative(double x, double y);
    void scroll(int steps, std::optional<QPointF> point = {});
    void swipe(QPointF from, QPointF to, double milliseconds, double settle = 0);
    void text(const QString &value);
    void release() noexcept;
    bool idle() const { return keys_.isEmpty() && buttons_.isEmpty(); }
};
} // namespace okww::runtime
