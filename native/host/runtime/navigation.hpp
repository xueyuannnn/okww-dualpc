#pragma once
#include "navigation_startup.hpp"
#include "task.hpp"
namespace okww::runtime {
class NavigationFailure : public std::runtime_error {
  public:
    explicit NavigationFailure(const QString &reason) : std::runtime_error(reason.toUtf8().constData()) {}
};
class RestartNavigationFailure final : public NavigationFailure {
  public:
    using NavigationFailure::NavigationFailure;
};
class CombatEntryTimeout final : public NavigationFailure {
  public:
    CombatEntryTimeout() : NavigationFailure("等待进入战斗超时，未记录为完成") {}
};
// Recovery retries navigation/observation checkpoints only. Resource decisions
// and actions are never repeated by this wrapper.
class Navigation {
    TaskContext &c_;
    int retryLimit() const;
    void retry(const QString &step, const std::function<void()> &operation);
    bool observe(const std::function<bool()> &condition, double timeout, double settle = 0);
    std::optional<Match> waitMatch(const QStringList &names, double timeout, MatchOptions options = {},
                                   double settle = 0);
    std::optional<Match> waypoint();

  public:
    explicit Navigation(TaskContext &context) : c_(context) {}
    bool inRealm();
    bool inWorld();
    bool waitTeam(double timeout = 10, bool required = true, bool back = false);
    void ensureMain(double timeout = 30, bool back = true, bool allowBook = false);
    void waitForRaidStartup(const std::function<RaidStartupScene()> &scene);
    void confirmDialog(bool right = true);
    void exitRealm(double timeout = 120);
    Match openBook(const QString &feature = "gray_book_all_monsters", bool reuseExisting = true);
    void ensureBookPage(const QString &feature, const QString &label,
                        const std::function<bool()> &confirmed,
                        const std::function<void()> &select = {},
                        const std::function<void()> &failure = {});
    void bookCategory(const QString &category, double after = 2);
    TextLine selectMonster(const QString &name, int maxPages = 40);
    void teleportNearest();
    void healAtBeacon();
    void startChallenge();
    void selectSoloDomain(const QString &weeklyLevel = {});
    void waitTravel();
    bool selectBookEntry(int serial, int total, const QVector<int> &structure = {}, bool fromEnd = false,
                         const QString &expectedCategory = {});
};
QString normalizeNavigationText(const QString &value);
std::optional<TextLine> domainDifficulty(const QVector<TextLine> &rows, const QString &level);
bool selectedDomainDifficulty(const cv::Mat &frame, const TextLine &line);
std::optional<TextLine> soloDomainButton(TaskContext &context, const QString &weeklyLevel = {});
double bookScrollPosition(int serial, int total, const QVector<int> &structure, double top);
} // namespace okww::runtime
