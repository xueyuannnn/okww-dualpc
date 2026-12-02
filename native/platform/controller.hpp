#pragma once
#include "common.hpp"
#include "desktop.hpp"
#include <map>
#include <optional>
namespace okww {
class CloudBrowser;
class LocalInputBlocked : public std::runtime_error {
  public:
    enum class Recovery { Wait, DismissRunDialog };
    const Recovery recovery;
    explicit LocalInputBlocked(const QString &message, Recovery action = Recovery::Wait)
        : std::runtime_error(message.toUtf8().constData()), recovery(action) {}
};
class Controller {
    friend struct ControllerProtocolSdk;
    friend struct ControllerLifecycleSdk;
    friend struct ControllerInputSdk;
    friend struct ControllerLocalSdk;
    Config cfg_;
    std::shared_ptr<CloudBrowser> browser_;
    SOCKET socket_ = INVALID_SOCKET;
    std::recursive_mutex mutex_;
    uint32_t index_ = 0, uuid_ = 0;
    bool connected_ = false;
    int buttons_ = 0, modifiers_ = 0;
    std::set<int> keys_;
    QString capability_;
    QList<QByteArray> history_;
    std::deque<double> latencyMs_;
    double latencyP50_ = 0, latencyP95_ = 0;
    std::unique_ptr<DesktopTarget> captureTarget_;
    std::unique_ptr<DesktopTarget> target_;
    std::function<QJsonObject()> localEnvironment_;
    std::function<QJsonObject()> originalWindow_;
    QJsonObject messageWindow_, absoluteWindow_;
    HWND messageForeground_ = nullptr;
    QPoint messagePoint_;
    std::map<std::pair<bool, int>, std::pair<QJsonObject, QPoint>> messageDown_;
    QJsonObject lastLocalEnvironment_;
    bool local() const { return cfg_.localInput(); }
    bool backgroundInput() const { return cfg_.originalLocal() && cfg_.s("original_pc.input") != "Pynput"; }
    QString protocol() const {
        return cfg_.originalLocal() ? (backgroundInput() ? "postmessage" : "pynput") : cfg_.s("kmbox.protocol");
    }
    QJsonObject originalTarget(const QString &launcher = {}) const;
    void windowInput(const INPUT &input, bool releasing, const QString &launcher, std::optional<QPoint> point = {});
    void localSend(std::vector<INPUT> inputs, bool releasing = false, const QString &gameEntryWindow = {});
    void noteLatency(i64 began);
    void recordPacket(const QByteArray &data);
    void exchange(uint32_t command, const QByteArray &payload = {});
    void mouse(uint32_t command, int x = 0, int y = 0, int wheel = 0);
    void keyboardReport();

  public:
    explicit Controller(Config c, std::function<QJsonObject()> localEnvironment = {}, std::shared_ptr<CloudBrowser> browser = {},
                        std::function<QJsonObject()> originalWindow = {})
        : cfg_(std::move(c)), browser_(std::move(browser)), localEnvironment_(std::move(localEnvironment)),
          originalWindow_(std::move(originalWindow)) {}
    ~Controller() { close(); }
    void connect();
    void close() noexcept;
    void release();
    void probe();
    void move(int x, int y);
    void absolute(int x, int y, int width, int height, const QString &gameEntryWindow = {});
    void button(const QString &name, bool down, const QString &gameEntryWindow = {});
    void key(int code, bool down);
    void wheel(int steps);
    bool connected();
    QJsonObject state();
    QList<QByteArray> history() {
        std::lock_guard lock(mutex_);
        return history_;
    }
};
} // namespace okww
