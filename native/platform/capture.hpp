#pragma once
#include "common.hpp"
#include <functional>
namespace okww {
class CloudBrowser;
struct Device {
    int index = 0;
    QString name, path;
};
struct Mode {
    int width = 0, height = 0;
    double fps = 0;
    QString fourcc;
    QJsonObject json() const {
        return {{"width", width}, {"height", height}, {"fps", fps}, {"fourcc", fourcc}};
    }
};
std::vector<Device> devices(const QString &backend);
std::vector<Mode> modes(const Config &config);
QJsonArray
captureCapabilities(const Config &config,
                    const std::function<std::vector<Device>(const QString &)> &enumerateDevices = devices,
                    const std::function<std::vector<Mode>(const Config &)> &enumerateModes = modes);
bool isBlackDesktopFrame(const QImage &image);
class Capture {
    friend struct CaptureFlowSdk;
    friend struct CaptureDsRunSdk;
    friend struct CaptureMfRunSdk;
    friend struct CaptureDesktopRunSdk;
    Config config_;
    std::shared_ptr<CloudBrowser> browser_;
    bool launchBrowser_ = false;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::array<std::shared_ptr<Frame>, 6> pool_;
    FramePtr latest_;
    QString error_;
    QString desktopRecovery_;
    QString originalBackend_;
    QJsonObject originalWindow_;
    bool ready_ = false;
    bool usingWin32Fallback_ = false;
    bool usingDxgiCompositionAssist_ = false;
    std::atomic<bool> stop_{false};
    uint64_t seq_ = 0;
    uint64_t unchangedPolls_ = 0;
    double negotiatedFps_ = 0;
    std::deque<i64> arrivals_;
    void run();
    void runDs();
    void runMf();
    void runDesktop();
    void runOriginalWindow();
    void runBrowser();

  public:
    explicit Capture(Config c, bool launchBrowser = false);
    ~Capture() { stop(); }
    void start();
    void stop();
    FramePtr next(uint64_t after);
    double fps();
    std::shared_ptr<CloudBrowser> browser() const { return browser_; }
    FramePtr latest();
    QJsonObject actual();
    QJsonObject originalWindow() { std::lock_guard lock(mutex_); return originalWindow_; }
    QString error();
    bool stopped() const { return stop_.load(); }
    void desktopRecovery(QString reason);
    bool recovering();
    void publish(const uint8_t *data, size_t length, int width, int height, int stride, PixelFormat format,
                 bool bottomUp, i64 stamp, bool compareContents = false);
    void verifyUnchangedDesktop(i64 stamp);
};
} // namespace okww
