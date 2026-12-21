#include "navigation.hpp"
#include "combat_vision.hpp"
#include "workflow_abi.hpp"
#include "book_rows.hpp"
#include "raid_exit.hpp"
#include "raid_revival_policy.hpp"
#include <opencv2/imgproc.hpp>
namespace okww::runtime {
namespace {
const QStringList guideTabs{"gray_book_quest", "gray_book_boss", "gray_book_weekly", "gray_book_all_monsters"};
const QHash<QString, QString> guideCategories{
    {"ningsu", "凝素领域|凝素領域|Forgery\\s*Challenge"},
    {"moni", "模拟领域|模擬領域|Simulation\\s*Challenge"},
    {"qiangdi", "讨伐强敌|討伐強敵|Boss\\s*Challenge"},
    {"wuyin", "无音区|無音區|无音清剿|無音清剿|Tacet\\s*(?:Suppression|Fields?)"},
    {"zhange", "战歌重奏|戰歌重奏|Weekly\\s*Challenge"},
    {"canxiang", "[残殘][象像]聚落|Tacet\\s*Discord\\s*Colon(?:y|ies)"},
    {"mengyan", "特异梦魇|特異夢魘|Special\\s*Nightmare"}};

std::optional<TextLine> guideCategoryLabel(TaskContext &c, const QString &name) {
    return matchingText(c.text(.08, .18, .37, .90, .65), "^(?:" + guideCategories.value(name) + ")$");
}
QRect guideCategorySample(TaskContext &c, const QString &name) {
    const auto label = guideCategoryLabel(c, name);
    if (!label) return {};
    const auto y = label->center().y() / c.frame.rows;
    return gameBox(c.frame, .28, y - .012, .32, y + .012);
}
bool confirmedCategory(const cv::Mat &frame, const QRect &area) {
    if (area.isEmpty() || !QRect(0, 0, frame.cols, frame.rows).contains(area)) return false;
    cv::Mat bright;
    cv::inRange(frame(cv::Rect(area.x(), area.y(), area.width(), area.height())),
                cv::Scalar(145, 145, 145), cv::Scalar(255, 255, 255), bright);
    return cv::countNonZero(bright) >= double(bright.total()) * .62;
}

bool matchMinimapIcon(TaskContext &context, const QString &name, double threshold) {
    if (context.find(name, {.threshold = threshold, .filter = Filter::White}))
        return true;
    // An inset remote image can shift the icon below the usual minimap position.
    // Keep the fallback close to that position and require a stronger match.
    return context.streamedCapture && context.streamedImage() &&
           bool(context.find(name, {.threshold = std::max(threshold, .72),
                                     .horizontal = .006, .vertical = .03, .filter = Filter::White}));
}

// Desktop and browser frames may render the white minimap icon slightly
// offset from the card reference. Keep both the crop and template narrow;
// this only supplies the icon witness, never the independent party witness.
bool desktopWorldIconNearAnchor(TaskContext &c) {
    const bool raidTask = c.task == "TowerTask" || c.task == "WastesTask" || c.task == "MatrixTask";
    if (!raidTask || (!c.streamedCapture && !c.cloudGame()) || c.frame.empty())
        return false;
    const QString name = "world_earth_icon";
    const QSize size(c.frame.cols, c.frame.rows);
    const auto anchor = c.templates.box(name, size);
    const auto pattern = c.templates.pattern(name, size);
    if (pattern.empty() || anchor.isEmpty())
        return false;
    const int dx = std::max(3, qRound(size.width() * .007));
    const int dy = std::max(3, qRound(size.height() * .012));
    const auto region = anchor.adjusted(-dx, -dy, dx, dy).intersected(QRect(QPoint(), size));
    if (region.isEmpty())
        return false;
    const auto search = filtered(c.frame(cv::Rect(region.x(), region.y(), region.width(), region.height())),
                                 Filter::White);
    if (search.type() != pattern.type())
        return false;
    for (const double scale : {1., 1.05, .95}) {
        const cv::Size dim(qRound(pattern.cols * scale), qRound(pattern.rows * scale));
        if (dim.width < 8 || dim.height < 8 || dim.width > search.cols || dim.height > search.rows)
            continue;
        cv::Mat candidate, scores;
        cv::resize(pattern, candidate, dim, 0., 0., cv::INTER_NEAREST);
        cv::matchTemplate(search, candidate, scores, cv::TM_CCOEFF_NORMED);
        double confidence = 0.;
        cv::minMaxLoc(scores, nullptr, &confidence);
        if (confidence >= .73)
            return true;
    }
    return false;
}

bool visibleWorldIconRightHalf(TaskContext &c) {
    const QString name = "world_earth_icon";
    const QSize size(c.frame.cols, c.frame.rows);
    auto pattern = c.templates.pattern(name, size);
    if (pattern.cols < 8 || pattern.rows < 8)
        return false;
    const int half = pattern.cols / 2;
    auto area = c.templates.box(name, size);
    area.setLeft(area.left() + half);
    const int margin = std::max(2, c.frame.rows / 270);
    area = area.adjusted(-margin, -margin, margin, margin).intersected(QRect(QPoint(), size));
    pattern = pattern.colRange(half, pattern.cols);
    if (area.width() < pattern.cols || area.height() < pattern.rows)
        return false;
    cv::Mat scores;
    cv::matchTemplate(filtered(c.frame(cv::Rect(area.x(), area.y(), area.width(), area.height())),
                               Filter::White), pattern, scores, cv::TM_CCOEFF_NORMED);
    double confidence = 0;
    cv::minMaxLoc(scores, nullptr, &confidence);
    return confidence >= .64;
}

std::optional<TextLine> challengeButtonText(TaskContext &context) {
    const QString challenge = "^(?:开启挑战|开始挑战|開啟挑戰|開始挑戰|Start\\s*Challenge)$";
    if (auto label = matchingText(context.text(.64, .82, .99, .98), challenge))
        return label;
    if (!context.streamedImage())
        return {};

    // Exclude stream statistics at the right edge and keep the adjacent team button as a second cue.
    const auto footer = context.text(.62, .80, .935, .98);
    const auto label = matchingText(footer, challenge);
    const auto quickSetup = matchingText(footer, "^(?:快速[编編][队隊]|Quick\\s*(?:Team\\s*)?(?:Setup|Formation))$");
    if (!label || !quickSetup)
        return {};
    const auto challengeArea = gameBox(context.frame, .76, .86, .935, .975);
    const auto quickSetupArea = gameBox(context.frame, .62, .86, .76, .975);
    if (challengeArea.contains(label->center().toPoint()) && quickSetupArea.contains(quickSetup->center().toPoint()) &&
        std::abs(label->center().y() - quickSetup->center().y()) <= context.frame.rows * .035)
        return label;
    return {};
}

std::optional<TextLine> readSoloDomainButton(TaskContext &c, const QString &weeklyLevel, bool entryProbe = false) {
    const auto footer = c.text(.62, .88, .97, .96, .72);
    const auto solo = matchingText(footer,
        "^(?:单人挑[战戰]|單人挑[战戰]|Solo\\s*Challenge|Single[- ]?Player\\s*Challenge)$");
    if (!solo || !gameBox(c.frame, .75, .88, .97, .96).contains(solo->center().toPoint()))
        return {};
    if (entryProbe || weeklyLevel.isEmpty())
        return solo;
    const auto chosen = domainDifficulty(c.text(.030, .113, .323, .660), weeklyLevel);
    return chosen ? solo : std::nullopt;
}

[[noreturn]] void navigationError(int reason, const QString &name = {}) {
    switch (reason) {
    case 0:
        throw NavigationFailure("等待队伍界面超时");
    case 1:
        throw NavigationFailure("未识别到对话框按钮");
    case 2:
        throw NavigationFailure("退出副本后未确认回到大世界");
    case 3:
        throw NavigationFailure("请从游戏内队伍界面开始任务");
    case 4:
        throw NavigationFailure("未找到索拉指南分类，请核对指南快捷键");
    case 5:
        throw NavigationFailure("索拉指南未保持打开，未继续操作菜单");
    case 6:
        throw NavigationFailure("敌迹搜索参数无效");
    case 9:
        throw NavigationFailure("地图上未识别到回血传送点");
    case 10:
        throw NavigationFailure("未识别到回血传送按钮");
    case 11:
        throw NavigationFailure("探测目标后地图未打开");
    case 12:
        throw NavigationFailure("未识别到传送按钮");
    case 13:
        fail("当前挑战等级无法掉落声骸，请提高 Boss 等级");
    case 14:
        throw NavigationFailure("未识别到开始挑战按钮");
    case 15:
        throw NavigationFailure("图鉴序号或滚动范围无效");
    case 16:
        throw NavigationFailure("图鉴分组数量无效");
    case 17:
        throw NavigationFailure("图鉴分组高度超出范围");
    case 18:
        throw NavigationFailure("未找到图鉴前往按钮");
    case 19:
        throw NavigationFailure("滚动后未找到图鉴前往按钮");
    case 20:
        throw NavigationFailure("前往副本后未识别到目标界面");
    case 21:
        throw NavigationFailure("仍在队伍界面，未打开索拉指南。请先在游戏内确认可以用指南快捷键打开");
    case 7:
        throw NavigationFailure("敌迹探寻列表中找不到 " + name + "，请确认已解锁及游戏语言");
    case 8:
        throw NavigationFailure("未知图鉴分类：" + name);
    default:
        fail("导航错误编号无效");
    }
}
struct NavigationBridge {
    TaskContext &c;
    QString name = "gray_book_all_monsters", step, expected, normalized, fingerprint, previous;
    QStringList names;
    MatchOptions options;
    QVector<int> structure;
    std::function<void()> operation;
    std::function<bool()> condition;
    std::function<RaidStartupScene()> startupScene;
    QJsonArray catalog;
    std::optional<Match> found, tab, best, item;
    std::optional<TextLine> label;
    TextLine resultLine;
    QPointF point;
    QVector<TextLine> lines;
    QVector<Match> rows;
    QVector<BookRow> bookRows, previousBookRows;
    QRect expectedBookCategory;
    QJsonArray bookObservations;
    QVector<Match> waypoints;
    QMap<QString, std::optional<Match>> guideMarkers;
    uint64_t guideFrameVersion = 0;
    QJsonObject guideProbe;
    std::optional<bool> lastGuideVisible;
    bool bookWheelPositioned = false;
    bool nextIsChallenge = false;
    int guideKeyAttempts = 0;
    double nextFailedChallengeProbe = 0.;

    bool leaveFailedChallenge() {
        const auto now = c.execution.now();
        if (now < nextFailedChallengeProbe) return false;
        nextFailedChallengeProbe = now + 0.8;
        if (matchingText(c.text(.35, .20, .65, .37, .72),
                         "^(?:挑战失败|挑戰失敗|Challenge\\s*Failed)$")) {
            const auto exit = matchingText(c.text(.28, .81, .46, .90, .72),
                                           "^(?:退出副本|Exit\\s*(?:Domain|Challenge|Instance)|Leave\\s*Domain)$");
            if (!exit) return false;
            if (c.info) c.info("中断自动继续", "退出上一轮失败的副本");
            c.click(*exit, 1.5);
            return true;
        }
        if (matchingText(c.text(.30, .25, .70, .48, .72),
                         "(?:确认离开|確認離開|确认退出|是否离开|Confirm\\s*(?:Exit|Leave)|Leave\\s*Domain)")) {
            const auto confirm = matchingText(c.text(.50, .55, .80, .78, .72),
                                              "^(?:确认|確認|确定|確定|Confirm|OK)$");
            if (!confirm) return false;
            if (c.info) c.info("中断自动继续", "确认离开当前副本");
            c.click(*confirm, 1.5);
            return true;
        }
        return false;
    }

    QRect guideSidebar() const {
        return c.templates.box("box_gray_book", {c.frame.cols, c.frame.rows});
    }
    std::optional<Match> guideMarker(const QString &feature) {
        if (guideFrameVersion != c.frameVersion) {
            guideMarkers.clear();
            guideFrameVersion = c.frameVersion;
        }
        if (const auto it = guideMarkers.constFind(feature); it != guideMarkers.cend())
            return it.value();

        const auto box = c.templates.box(feature, {c.frame.cols, c.frame.rows});
        const auto area = box.adjusted(-box.width() / 2, -box.height() * 2 / 3,
                                       box.width() / 2, box.height() * 2 / 3) & guideSidebar();
        QStringList variants{feature};
        if (feature == "gray_book_boss")
            variants << "gray_book_boss_highlight";
        std::optional<Match> match;
        for (const auto &variant : variants) {
            for (const auto scale : {1., .9, 1.1, .8, 1.2, .72, 1.3}) {
                const auto candidate = c.find(variant, {.threshold = .76, .search = area,
                    .grayscale = true, .templateScale = scale, .blurSigma = .5});
                if (candidate && (!match || candidate->confidence > match->confidence))
                    match = candidate;
                if (match && match->confidence >= .95)
                    break;
            }
        }
        guideMarkers.insert(feature, match);
        return match;
    }
    bool bookVisible() {
        const bool teamVisible = c.inTeam();
        const bool local = c.streamedCapture && c.localDesktopGame;
        if (teamVisible && !local)
            return false;
        if (!teamVisible && c.findAny(guideTabs, {.threshold = .75, .search = guideSidebar(), .grayscale = true}))
            return true;
        if (!c.streamedCapture && !c.browserCapture)
            return false;
        int markers = 0;
        for (const auto &feature : guideTabs) {
            const auto marker = guideMarker(feature);
            if (marker && (!teamVisible || marker->confidence >= .85) && ++markers >= 2)
                return true;
        }
        return false;
    }
    std::optional<Match> findBookTab(double threshold) {
        auto match = c.find(name, {.threshold = threshold, .search = guideSidebar(), .grayscale = true});
        const bool teamVisible = c.streamedCapture && c.localDesktopGame && c.inTeam();
        guideProbe = {{"frame_width", c.frame.cols}, {"frame_height", c.frame.rows},
                      {"standard_match", bool(match)}, {"team_hud_visible", teamVisible}};
        // An inactive activity icon can be dimmed by the selected materials
        // tab. Require the highlighted materials icon before retrying with a
        // lower threshold, and search only the activity icon's own slot.
        if (!c.streamedCapture && !c.browserCapture && name == "gray_book_quest" && !match) {
            const auto exact = c.templates.box(name, {c.frame.cols, c.frame.rows});
            const auto slot = exact.adjusted(-exact.width() / 4, -exact.height() / 4,
                                              exact.width() / 4, exact.height() / 4) & guideSidebar();
            if (c.find("gray_book_boss_highlight", {.threshold = .83, .grayscale = true})) {
                match = c.find(name, {.threshold = .65, .search = slot, .grayscale = true});
                guideProbe.insert("materials_page_activity_match", bool(match));
            }
        }
        if ((match && !teamVisible) || (!c.streamedCapture && !c.browserCapture) || !guideTabs.contains(name))
            return match;

        match = guideMarker(name);
        guideProbe.insert("scaled_match", bool(match));
        if (match && (!teamVisible || match->confidence >= .85)) {
            guideProbe.insert("scaled_score", match->confidence);
            for (const auto &feature : guideTabs) {
                if (feature == name)
                    continue;
                const auto peer = guideMarker(feature);
                if (peer && (!teamVisible || peer->confidence >= .85)) {
                    guideProbe.insert("other_marker", feature);
                    return match;
                }
            }
        }
        return std::nullopt;
    }

    QString key(int index) {
        const QStringList keys{"esc", "alt", "ctrl", "a", "backspace"};
        if (index == 5)
            return c.hotkey("Guidebook Key", c.hotkey("索拉指南", "f2"));
        return keys.at(index);
    }
    std::array<double, 3> run(rust::WorkflowMethod method, std::initializer_list<double> args = {}) {
        return rust::workflowRun(
            method, std::span<const double>(args.begin(), args.size()),
            [&](rust::WorkflowOp op, const double *a, double *out) {
                switch (op) {
                case rust::WorkflowOp::Now: {
                    out[0] = c.execution.now();
                    break;
                }
                case rust::WorkflowOp::Checkpoint: {
                    c.execution.checkpoint();
                    break;
                }
                case rust::WorkflowOp::Refresh: {
                    c.refresh();
                    break;
                }
                case rust::WorkflowOp::ExecutionWait: {
                    c.execution.wait(a[0]);
                    break;
                }
                case rust::WorkflowOp::Sleep: {
                    c.sleep(a[0]);
                    break;
                }
                case rust::WorkflowOp::InvalidCondition: {
                    fail("等待条件参数无效");
                    break;
                }
                case rust::WorkflowOp::InCombat: {
                    out[0] = c.state->inCombat;
                    break;
                }
                case rust::WorkflowOp::CanBackToWorld:
                    out[0] = c.canBackToWorld();
                    break;
                case rust::WorkflowOp::LeaveFailedChallenge:
                    out[0] = leaveFailedChallenge();
                    break;
                case rust::WorkflowOp::DesktopCapture:
                    out[0] = c.streamedCapture || c.browserCapture;
                    break;
                case rust::WorkflowOp::LocalDesktopGuide:
                    out[0] = c.streamedCapture && c.localDesktopGame;
                    break;
                case rust::WorkflowOp::RetryingStep: {
                    out[0] = c.state->retryingStep;
                    break;
                }
                case rust::WorkflowOp::SetRetryingStep: {
                    c.state->retryingStep = a[0] != 0;
                    break;
                }
                case rust::WorkflowOp::RecoveryEnabled: {
                    out[0] = c.profile.value("Task Recovery", "Resume Interrupted Tasks", true).toBool();
                    break;
                }
                case rust::WorkflowOp::CatalogCount: {
                    catalog = c.profile.catalog()["tasks"].toArray();
                    out[0] = double(catalog.size());
                    break;
                }
                case rust::WorkflowOp::IsCurrentTrigger: {
                    const auto item = catalog.at(int(a[0])).toObject();
                    out[0] = item["id"].toString() == c.task && item["trigger"].toBool();
                    break;
                }
                case rust::WorkflowOp::RecoveryLimit: {
                    out[0] = c.profile.value("Task Recovery", "Recovery Retry Limit", 3).toInt();
                    break;
                }
                case rust::WorkflowOp::Operation: {
                    operation();
                    break;
                }
                case rust::WorkflowOp::Condition: {
                    out[0] = startupScene ? double(startupScene()) : double(condition());
                    break;
                }
                case rust::WorkflowOp::HasInfo: {
                    out[0] = bool(c.info);
                    break;
                }
                case rust::WorkflowOp::RecoveryNotice: {
                    const QStringList labels{"返回队伍界面", "返回大世界", "打开索拉指南", "点击传送",
                                             "开始挑战"};
                    const QString label = a[0] < 0 ? step : labels.at(int(a[0]));
                    c.info("中断自动继续", QString("%1 · %2/%3").arg(label).arg(int(a[1])).arg(int(a[2])));
                    break;
                }
                case rust::WorkflowOp::RealmIcon: {
                    out[0] = matchMinimapIcon(c, "illusive_realm_exit", a[0]) ||
                             (c.streamedImage() && !matchMinimapIcon(c, "world_earth_icon", .55) &&
                              !desktopWorldIconNearAnchor(c) && bool(c.find("illusive_realm_exit",
                                          {.threshold = std::min(a[0], .60), .filter = Filter::White, .blurSigma = .55})));
                    break;
                }
                case rust::WorkflowOp::WorldIcon: {
                    // A performance overlay can cover the left side of the minimap icon.
                    out[0] = matchMinimapIcon(c, "world_earth_icon", a[0]) ||
                             desktopWorldIconNearAnchor(c) ||
                             (c.streamedCapture && c.streamedImage() &&
                              !matchMinimapIcon(c, "illusive_realm_exit", .7) && visibleWorldIconRightHalf(c));
                    break;
                }
                case rust::WorkflowOp::InTeam: {
                    out[0] = c.inTeam();
                    break;
                }
                case rust::WorkflowOp::Key: {
                    const auto index = int(a[0]);
                    const bool localGuideKey = index == 5 && c.streamedCapture && c.localDesktopGame;
                    if (index == 5)
                        ++guideKeyAttempts;
                    c.key(key(index), a[1], localGuideKey ? .12 : .02);
                    break;
                }
                case rust::WorkflowOp::KeyDown: {
                    c.input.keyDown(key(int(a[0])));
                    break;
                }
                case rust::WorkflowOp::KeyUp: {
                    c.input.keyUp(key(int(a[0])));
                    break;
                }
                case rust::WorkflowOp::ReleaseInput: {
                    c.input.release();
                    break;
                }
                case rust::WorkflowOp::ClickRelative: {
                    c.clickRelative(a[0], a[1], a[2]);
                    break;
                }
                case rust::WorkflowOp::Scroll: {
                    if (a[0] == 0.) {
                        c.input.swipe(QPointF(c.frame.cols * a[1], c.frame.rows * a[2]),
                                      QPointF(c.frame.cols * a[1], c.frame.rows * a[3]), 280., 0.12);
                        bookWheelPositioned = false;
                        break;
                    }
                    const QPointF point(c.frame.cols * a[1], c.frame.rows * a[2]);
                    const bool onBookList = a[1] == .53 && a[2] == .55;
                    c.input.scroll(int(a[0]), onBookList && bookWheelPositioned ? std::nullopt : std::optional(point));
                    bookWheelPositioned = onBookList;
                    break;
                }
                case rust::WorkflowOp::FindConfirm: {
                    // EnsureMain/OpenBook can fall into generic realm recovery.
                    // Daily startup must never convert a right-hand generic
                    // button into a confirmation, even if OCR misses the modal.
                    if((c.task=="DailyTask"||c.task=="DailyTask2")&&
                       (method==rust::WorkflowMethod::OpenBook||method==rust::WorkflowMethod::EnsureMain)){
                        throw ExecutionFailure("每日任务：未核对返回大世界，已阻止通用确认按钮。",
                                               raid::dailyRaidExitUnconfirmed);
                    }
                    const auto names = a[0] != 0 ? QStringList{"confirm_btn_hcenter_vcenter",
                                                               "confirm_btn_highlight_hcenter_vcenter"}
                                                 : QStringList{"cancel_button_hcenter_vcenter",
                                                               "cancel_button_highlight_hcenter_vcenter"};
                    found = c.findAny(names);
                    out[0] = found.has_value();
                    break;
                }
                case rust::WorkflowOp::ClickFound: {
                    c.click(*found, a[0]);
                    break;
                }
                case rust::WorkflowOp::FindNamed: {
                    found = c.findAny(names, options);
                    out[0] = found.has_value();
                    break;
                }
                case rust::WorkflowOp::FindExit: {
                    found = c.findAny({"gray_confirm_exit_button"}, {.threshold = a[0]});
                    out[0] = found.has_value();
                    break;
                }
                case rust::WorkflowOp::ClickExitLeft: {
                    if((c.task=="DailyTask"||c.task=="DailyTask2")&&
                       (method==rust::WorkflowMethod::OpenBook||method==rust::WorkflowMethod::EnsureMain)){
                        // The template finds a generic right button, then guesses
                        // the left coordinate. Only the raid-specific path may exit.
                        throw ExecutionFailure("每日任务：未确认副本退出按钮，已停止，未点击。",
                                               raid::dailyRaidExitUnconfirmed);
                    }
                    c.click(QPointF(found->box.x() - found->box.width(), found->center().y()), a[0]);
                    break;
                }
                case rust::WorkflowOp::LoggedIn: {
                    out[0] = c.state->loggedIn;
                    break;
                }
                case rust::WorkflowOp::SetLoggedIn: {
                    c.state->loggedIn = a[0] != 0;
                    break;
                }
                case rust::WorkflowOp::Login: {
                    out[0] = c.login();
                    break;
                }
                case rust::WorkflowOp::MonthlyCard: {
                    out[0] = c.monthlyCard();
                    break;
                }
                case rust::WorkflowOp::ClearTab: {
                    tab.reset();
                    break;
                }
                case rust::WorkflowOp::BookVisible:
                    lastGuideVisible = bookVisible();
                    out[0] = *lastGuideVisible;
                    break;
                case rust::WorkflowOp::FindBookTab: {
                    tab = findBookTab(a[0]);
                    out[0] = tab.has_value();
                    break;
                }
                case rust::WorkflowOp::ClickTab: {
                    c.click(*tab, a[0]);
                    break;
                }
                case rust::WorkflowOp::NormalizedNameEmpty: {
                    out[0] = normalizeNavigationText(name).isEmpty();
                    break;
                }
                case rust::WorkflowOp::BuildExpectedName: {
                    expected = normalizeNavigationText(name);
                    break;
                }
                case rust::WorkflowOp::ReadMonsterText: {
                    lines = c.text(.1, .18, .365, .85, a[0]);
                    out[0] = double(lines.size());
                    break;
                }
                case rust::WorkflowOp::ClearFingerprint: {
                    fingerprint.clear();
                    break;
                }
                case rust::WorkflowOp::NormalizeMonsterLine: {
                    normalized = normalizeNavigationText(lines.at(int(a[0])).text);
                    break;
                }
                case rust::WorkflowOp::MonsterNameMatches: {
                    out[0] = normalized == expected;
                    break;
                }
                case rust::WorkflowOp::ClickMonsterLine: {
                    resultLine = lines.at(int(a[0]));
                    c.click(resultLine, a[1]);
                    break;
                }
                case rust::WorkflowOp::MonsterLineY: {
                    out[0] = lines.at(int(a[0])).box.y();
                    break;
                }
                case rust::WorkflowOp::PixelRound: {
                    out[0] = pixelRound(a[0]);
                    break;
                }
                case rust::WorkflowOp::AppendFingerprint: {
                    fingerprint += normalized + ":" + QString::number(int(a[0])) + "|";
                    break;
                }
                case rust::WorkflowOp::FingerprintEmpty: {
                    out[0] = fingerprint.isEmpty();
                    break;
                }
                case rust::WorkflowOp::FingerprintMatches: {
                    out[0] = fingerprint == previous;
                    break;
                }
                case rust::WorkflowOp::StoreFingerprint: {
                    previous = fingerprint;
                    break;
                }
                case rust::WorkflowOp::CategoryKind: {
                    out[0] =
                        QStringList{"ningsu", "moni", "qiangdi", "wuyin", "zhange", "canxiang", "mengyan"}
                            .indexOf(name);
                    break;
                }
                case rust::WorkflowOp::FindBookCategory: {
                    label=guideCategoryLabel(c,name);
                    found=label ? std::optional<Match>{{"book_category",label->box,label->confidence}} : std::nullopt;
                    out[0]=found.has_value();
                    break;
                }
                case rust::WorkflowOp::WaypointCandidates: {
                    waypoints.clear();
                    const auto area = gameBox(c.frame, .1, .1, .9, .9);
                    for (const auto &name : {"map_way_point", "map_way_point_big"})
                        waypoints += c.templates.find(c.frame, name, {.threshold = .6, .search = area});
                    out[0] = waypoints.size();
                    break;
                }
                case rust::WorkflowOp::WaypointGeometry: {
                    const auto point = waypoints.at(int(a[0])).center();
                    out[0] = point.x(); out[1] = point.y();
                    break;
                }
                case rust::WorkflowOp::WaypointFrameSize:
                    out[0] = c.frame.cols; out[1] = c.frame.rows;
                    break;
                case rust::WorkflowOp::SelectWaypointCandidate:
                    best = waypoints.at(int(a[0]));
                    break;
                case rust::WorkflowOp::CloseWaypointSelection:
                    c.clickRelative(.06, .5, 1.);
                    break;
                case rust::WorkflowOp::ClearWaypoint: {
                    best.reset();
                    break;
                }
                case rust::WorkflowOp::FindWaypoint: {
                    const QStringList names{"map_way_point", "map_way_point_big"};
                    item = c.find(names.at(int(a[0])),
                                  {.threshold = a[1], .search = gameBox(c.frame, .1, .1, .9, .9)});
                    out[0] = item.has_value();
                    break;
                }
                case rust::WorkflowOp::WaypointExists: {
                    out[0] = best.has_value();
                    break;
                }
                case rust::WorkflowOp::ItemConfidence: {
                    out[0] = item->confidence;
                    break;
                }
                case rust::WorkflowOp::WaypointConfidence: {
                    out[0] = best->confidence;
                    break;
                }
                case rust::WorkflowOp::StoreWaypoint: {
                    best = item;
                    break;
                }
                case rust::WorkflowOp::ClickWaypoint: {
                    c.click(*best, a[0]);
                    break;
                }
                case rust::WorkflowOp::FindTravel: {
                    found = c.findAny({"gray_teleport"});
                    out[0] = found.has_value();
                    break;
                }
                case rust::WorkflowOp::FindWaypointPopup: {
                    found =
                        c.find("map_way_point", {.search = c.templates.box("map_way_point_pop_up_box",
                                                                           {c.frame.cols, c.frame.rows})});
                    out[0] = found.has_value();
                    break;
                }
                case rust::WorkflowOp::ClickTravelRight: {
                    c.click(QPointF(found->box.x() + found->box.width() * 1.5, found->center().y()), a[0]);
                    break;
                }
                case rust::WorkflowOp::DefaultBookName: {
                    name = "gray_book_all_monsters";
                    break;
                }
                case rust::WorkflowOp::LanguageKind: {
                    out[0] = QStringList{"en_US", "zh_TW"}.indexOf(c.gameLanguage);
                    break;
                }
                case rust::WorkflowOp::CrownlessName: {
                    const QStringList names{"Crownless", "無冠者", "无冠者"};
                    name = names.at(a[0] < 0 ? 2 : int(a[0]));
                    break;
                }
                case rust::WorkflowOp::TravelButton: {
                    out[0] = c.travelButton();
                    break;
                }
                case rust::WorkflowOp::FindStartChallenge: {
                    found = c.find("team_start_challenge");
                    out[0] = found.has_value();
                    break;
                }
                case rust::WorkflowOp::StoreMatchPoint: {
                    point = found->center();
                    break;
                }
                case rust::WorkflowOp::FindChallengeText: {
                    label = challengeButtonText(c);
                    out[0] = label.has_value();
                    break;
                }
                case rust::WorkflowOp::StoreTextPoint: {
                    point = label->center();
                    break;
                }
                case rust::WorkflowOp::NoEchoDrop: {
                    out[0] = bool(matchingText(
                        c.text(.22, .4, .78, .57),
                        "无法掉落任何声骸|無法掉落任何聲骸|(?:no|cannot\\s+drop)\\s+(?:any\\s+)?echo"));
                    break;
                }
                case rust::WorkflowOp::AdvancedSkillMode: {
                    out[0] = c.setting("Advanced Skill Material Mode", false).toBool();
                    break;
                }
                case rust::WorkflowOp::ClickPoint: {
                    c.click(point, a[0]);
                    break;
                }
                case rust::WorkflowOp::SkipConfirm: {
                    out[0] = c.skipConfirm();
                    break;
                }
                case rust::WorkflowOp::StructureCount: {
                    out[0] = double(structure.size());
                    break;
                }
                case rust::WorkflowOp::StructureValue: {
                    out[0] = structure.at(int(a[0]));
                    break;
                }
                case rust::WorkflowOp::BookScrollTop: {
                    const auto bars = colorRectangles(c.frame, {{190, 190, 190}, {255, 255, 255}},
                                                      c.frame.cols * 5. / 2560, c.frame.rows * 10. / 1440, -1,
                                                      gameBox(c.frame, .969, .191, .978, .271), .8);
                    out[0] = bars.empty() ? 424. / 2160 : double(bars.front().box.y()) / c.frame.rows;
                    break;
                }
                case rust::WorkflowOp::ReadProceedRows: {
                    c.refresh();
                    if (!expectedBookCategory.isEmpty() && !confirmedCategory(c.frame, expectedBookCategory))
                        throw NavigationFailure("当前已离开目标副本分类，暂停滚动和选行");
                    bookRows=readBookRows(c);
                    rows.clear();
                    for(const auto &row:bookRows)rows.append(row.button);
                    QJsonArray observation;
                    for(const auto &row:bookRows)observation.append(QJsonObject{{"title",row.title},
                        {"y",row.button.center().y()/c.frame.rows},{"confidence",row.button.confidence}});
                    bookObservations.append(observation);
                    if(bookObservations.size()>12)bookObservations.removeFirst();
                    out[0] = double(rows.size());
                    break;
                }
                case rust::WorkflowOp::BookAtTop:
                    out[0]=bookListBoundary(c,a[0]!=0.,a[0]==2.);
                    break;
                case rust::WorkflowOp::StoreBookRows:
                    previousBookRows=bookRows;
                    break;
                case rust::WorkflowOp::CompareBookRows:
                    out[0]=bookRowSimilarity(previousBookRows.at(int(a[0])),bookRows.at(int(a[1])),a[2]!=0);
                    out[1]=(previousBookRows.at(int(a[0])).button.center().y()-bookRows.at(int(a[1])).button.center().y())/c.frame.rows;
                    out[2]=previousBookRows.at(int(a[0])).title.isEmpty() && bookRows.at(int(a[1])).title.isEmpty() &&
                        previousBookRows.at(int(a[0])).button.center().y()<c.frame.rows*.30 &&
                        bookRows.at(int(a[1])).button.center().y()<c.frame.rows*.30;
                    break;
                case rust::WorkflowOp::BookSelectionFailure: {
                    QJsonArray observed;
                    for(const auto &row:bookRows)observed.append(QJsonObject{{"title",row.title},
                        {"button",QJsonArray{row.button.box.x(),row.button.box.y(),row.button.box.width(),row.button.box.height()}}});
                    QJsonArray comparisons;
                    for(const auto &previousRow:previousBookRows) {
                        QJsonArray scores;
                        for(const auto &row:bookRows)scores.append(QJsonObject{
                            {"visual",bookRowVisualSimilarity(previousRow,row)},
                            {"identity",bookRowSimilarity(previousRow,row)}});
                        comparisons.append(scores);
                    }
                    const QStringList reasons{"列表复位后未稳定", "目标行未稳定或超出列表实际数量",
                                              "滚动前后未确认重叠行", "未确认无音区列表已滚动到底"};
                    const auto reason = reasons.at(int(a[2]));
                    if(c.diagnostic)c.diagnostic("索拉指南选行未确认",{{"requested_index",a[0]},
                        {"total",a[1]},{"rows",observed},{"reason",a[2]},
                        {"reason_text",reason},{"observations",bookObservations},{"comparisons",comparisons}});
                    throw NavigationFailure(int(a[2]) == 1
                        ? QString("未能定位到第 %1 项，请检查序号是否超出当前列表实际数量").arg(int(a[0]))
                        : QString("索拉指南目标行未确认，已保留当前页面与选行记录"));
                }
                case rust::WorkflowOp::LastRowAbove: {
                    out[0] = rows.back().box.y() < c.frame.rows * a[0];
                    break;
                }
                case rust::WorkflowOp::ClickProceedRow: {
                    const auto &row = bookRows.at(int(a[0]));
                    const auto button = row.button.center().toPoint();
                    if (c.info)
                        c.info("目标副本", QString(a[2] < 0 ? "索拉指南末尾第 %1 项 · %2（%3, %4）"
                                                          : "索拉指南第 %1 项 · %2（%3, %4）")
                                                .arg(int(std::abs(a[2]))).arg(row.title)
                                                .arg(button.x()).arg(button.y()));
                    c.click(row.button, a[1]);
                    break;
                }
                case rust::WorkflowOp::BookEntryStillVisible: {
                    c.refresh();
                    const auto index = int(a[0]);
                    if (!bookVisible() || index < 0 || index >= previousBookRows.size() ||
                        (!expectedBookCategory.isEmpty() && !confirmedCategory(c.frame, expectedBookCategory)) ||
                        c.findAny({"confirm_btn_hcenter_vcenter", "confirm_btn_highlight_hcenter_vcenter",
                                   "cancel_button_hcenter_vcenter", "cancel_button_highlight_hcenter_vcenter"}) ||
                        matchingText(c.text(.22, .46, .78, .69, .7),
                                     "^(?:[确確][认認]|取消|Confirm|Cancel)$"))
                        break;
                    auto refreshed = readBookRows(c);
                    if (refreshed.size() != previousBookRows.size()) break;
                    for (qsizetype i = 0; i < refreshed.size(); ++i) {
                        const auto displaced = refreshed.at(i).button.center() - previousBookRows.at(i).button.center();
                        if (std::abs(displaced.y()) > c.frame.rows * .014 ||
                            std::abs(displaced.x()) > c.frame.cols * .035 ||
                            bookRowSimilarity(previousBookRows.at(i), refreshed.at(i), true) < .88)
                            return;
                    }
                    bookRows = std::move(refreshed);
                    out[0] = 1;
                    break;
                }
                case rust::WorkflowOp::BookEntryTransitionFailure: {
                    const auto &row = previousBookRows.at(int(a[0]));
                    const auto point = row.button.center().toPoint();
                    if (c.diagnostic)
                        c.diagnostic("点击副本后未确认页面切换",
                                     {{"title", row.title}, {"button", QJsonArray{point.x(), point.y()}},
                                      {"selection_observations", bookObservations}});
                    break;
                }
                case rust::WorkflowOp::FindNextInterface: {
                    nextIsChallenge = false;
                    if (c.findAny({"fast_travel_custom", "gray_teleport", "remove_custom"})) {
                        out[0] = true;
                        break;
                    }
                    nextIsChallenge = c.find("team_start_challenge").has_value();
                    if (!nextIsChallenge && !bookVisible())
                        nextIsChallenge = readSoloDomainButton(c, {}, true).has_value();
                    if (!nextIsChallenge && c.find("team_close")) {
                        nextIsChallenge = matchingText(c.text(.63, .85, .96, .96, .65),
                            "^(?:单人挑[战戰]|單人挑[战戰]|Solo\\s*Challenge|Single[- ]?Player\\s*Challenge)$").has_value();
                    }
                    if (!nextIsChallenge && !bookVisible()) {
                        nextIsChallenge = challengeButtonText(c).has_value();
                    }
                    out[0] = nextIsChallenge;
                    break;
                }
                case rust::WorkflowOp::WeeklyTeleport: {
                    out[0] = c.setting("Teleport to Boss").toString() == "Weekly Challenge";
                    break;
                }
                case rust::WorkflowOp::EarlyTeleportWarning: {
                    QString joined;
                    for (const auto &line : c.text(.23, .4, .78, .57))
                        joined += line.text;
                    joined = normalizeNavigationText(joined).replace("劇情", "剧情");
                    out[0] = QRegularExpression(
                                 "提前到[达達]目[标標]位置可能影[响響]剧情[体體][验驗].*是否[确確][认認]前往")
                                 .match(joined)
                                 .hasMatch();
                    break;
                }
                case rust::WorkflowOp::NextIsTeamClose: {
                    out[0] = nextIsChallenge;
                    break;
                }
                case rust::WorkflowOp::Throw: {
                    navigationError(int(a[0]), name);
                    break;
                }
                default:
                    fail("Rust 导航宿主操作无效");
                }
            });
    }
};
} // namespace
QString normalizeNavigationText(const QString &value) {
    auto out = value.toCaseFolded();
    out.remove(QRegularExpression("\\s+"));
    return out;
}
double bookScrollPosition(int serial, int total, const QVector<int> &structure, double top) {
    const std::array args{double(serial), double(total), top};
    return rust::workflowRun(rust::WorkflowMethod::BookScroll, args,
                             [&](rust::WorkflowOp op, const double *a, double *out) {
                                 switch (op) {
                                 case rust::WorkflowOp::StructureCount:
                                     out[0] = double(structure.size());
                                     break;
                                 case rust::WorkflowOp::StructureValue:
                                     out[0] = structure.at(int(a[0]));
                                     break;
                                 case rust::WorkflowOp::Throw:
                                     navigationError(int(a[0]));
                                     break;
                                 default:
                                     fail("Rust 图鉴滚动宿主操作无效");
                                 }
                             })[0];
}
int Navigation::retryLimit() const {
    NavigationBridge b{c_};
    return int(b.run(rust::WorkflowMethod::RetryLimit)[0]);
}
void Navigation::retry(const QString &step, const std::function<void()> &operation) {
    NavigationBridge b{c_};
    b.step = step;
    b.operation = operation;
    b.run(rust::WorkflowMethod::Retry);
}
bool Navigation::observe(const std::function<bool()> &condition, double timeout, double settle) {
    NavigationBridge b{c_};
    b.condition = condition;
    return b.run(rust::WorkflowMethod::Observe, {timeout, settle})[0] != 0;
}
std::optional<Match> Navigation::waitMatch(const QStringList &names, double timeout, MatchOptions options,
                                           double settle) {
    NavigationBridge b{c_};
    b.names = names;
    b.options = options;
    if (b.run(rust::WorkflowMethod::WaitMatch, {timeout, settle})[0] == 0)
        return {};
    return b.found;
}
bool Navigation::inRealm() {
    NavigationBridge b{c_};
    return b.run(rust::WorkflowMethod::InRealm)[0] != 0;
}
bool Navigation::inWorld() {
    NavigationBridge b{c_};
    return b.run(rust::WorkflowMethod::InWorld)[0] != 0;
}
bool Navigation::waitTeam(double timeout, bool required, bool back) {
    NavigationBridge b{c_};
    return b.run(rust::WorkflowMethod::WaitTeam, {timeout, double(required), double(back)})[0] != 0;
}
void Navigation::confirmDialog(bool right) {
    NavigationBridge b{c_};
    b.run(rust::WorkflowMethod::Confirm, {double(right)});
}
void Navigation::exitRealm(double timeout) {
    NavigationBridge b{c_};
    b.run(rust::WorkflowMethod::ExitRealm, {timeout});
}
void Navigation::ensureMain(double timeout, bool back, bool allowBook) {
    NavigationBridge b{c_};
    const auto scene = allowBook ? MainScene::WorldOrGuide : MainScene::World;
    b.run(rust::WorkflowMethod::EnsureMain, {timeout, double(back), double(scene)});
}
void Navigation::waitForRaidStartup(const std::function<RaidStartupScene()> &scene) {
    NavigationBridge b{c_};
    b.startupScene = scene;
    b.run(rust::WorkflowMethod::EnsureMain, {30., 0., double(MainScene::RaidStartup)});
}
void Navigation::ensureBookPage(const QString &feature, const QString &label,
                                const std::function<bool()> &confirmed,
                                const std::function<void()> &select,
                                const std::function<void()> &failure) {
    rust::workflowRun(rust::WorkflowMethod::VerifiedBookPage,{},[&](rust::WorkflowOp op,const double *a,double *out) {
        switch(op) {
        case rust::WorkflowOp::Refresh:c_.refresh();break;
        case rust::WorkflowOp::Checkpoint:c_.execution.checkpoint();break;
        case rust::WorkflowOp::Now:out[0]=c_.execution.now();break;
        case rust::WorkflowOp::ExecutionWait:c_.execution.wait(a[0]);break;
        case rust::WorkflowOp::Sleep:c_.sleep(a[0]);break;
        case rust::WorkflowOp::GuidePageMatches:out[0]=confirmed();break;
        case rust::WorkflowOp::GuidePageOpen:openBook(feature,true);break;
        case rust::WorkflowOp::GuidePageSelect:if(select)select();break;
        case rust::WorkflowOp::GuidePageRetryInfo:
            if(c_.info)c_.info("页面切换",QString("等待%1未完成，重新选择标签（%2/2）").arg(label).arg(int(a[0])));
            break;
        case rust::WorkflowOp::GuidePageFailure:
            if(failure)failure();
            if(c_.diagnostic)c_.diagnostic("指南页面未切换",{{"expected_page",label},{"tab",feature},{"attempts",3}});
            throw NavigationFailure("未确认已进入"+label+"，已保留当前页面与识别记录");
        default:fail("Rust 指南页面确认宿主无效");
        }
    });
}
Match Navigation::openBook(const QString &feature, bool reuseExisting) {
    NavigationBridge b{c_};
    b.name = feature;
    try {
        b.run(rust::WorkflowMethod::OpenBook, {double(reuseExisting)});
    } catch (const NavigationFailure &error) {
        if (c_.diagnostic) {
            QJsonObject details{{"tab", feature}, {"guide_hotkey", b.key(5)},
                {"hotkey_attempts", b.guideKeyAttempts}, {"desktop_capture", c_.streamedCapture},
                {"party_observation", c_.partyObservation}, {"tab_observation", b.guideProbe},
                {"navigation_error", QString::fromUtf8(error.what())}};
            if (b.lastGuideVisible)
                details.insert("last_guide_visible", *b.lastGuideVisible);
            c_.diagnostic("索拉指南导航失败", details);
        }
        throw;
    }
    return *b.tab;
}
TextLine Navigation::selectMonster(const QString &name, int maxPages) {
    NavigationBridge b{c_};
    b.name = name;
    b.run(rust::WorkflowMethod::SelectMonster, {double(maxPages)});
    return b.resultLine;
}
void Navigation::bookCategory(const QString &category, double after) {
    NavigationBridge b{c_};
    b.name = category;
    if (c_.browserCapture && (category == "zhange" || category == "qiangdi")) {
        ensureBookPage("gray_book_boss", category == "zhange" ? "战歌重奏" : "讨伐强敌",
            [&] { return confirmedCategory(c_.frame, guideCategorySample(c_, category)); },
            [&] { b.run(rust::WorkflowMethod::Category, {after}); });
        return;
    }
    b.run(rust::WorkflowMethod::Category, {after});
}
std::optional<Match> Navigation::waypoint() {
    NavigationBridge b{c_};
    b.run(rust::WorkflowMethod::Waypoint);
    return b.best;
}
void Navigation::teleportNearest() {
    NavigationBridge b{c_};
    b.run(rust::WorkflowMethod::Teleport);
}
void Navigation::healAtBeacon() {
    NavigationBridge b{c_};
    b.run(rust::WorkflowMethod::Heal);
}
void Navigation::waitTravel() {
    NavigationBridge b{c_};
    b.run(rust::WorkflowMethod::Travel);
}
void Navigation::startChallenge() {
    NavigationBridge b{c_};
    b.run(rust::WorkflowMethod::StartChallenge);
}

std::optional<TextLine> domainDifficulty(const QVector<TextLine> &rows, const QString &level) {
    const QString prefix = "^(?:(?:Lv\\.?|(?:Recommended\\s*)?Level|(?:推荐|推薦)?\\s*等[级級])\\s*[:：]?\\s*)?";
    return matchingText(rows, prefix + QRegularExpression::escape(level) + "(?:\\s*[级級])?$");
}
bool selectedDomainDifficulty(const cv::Mat &frame, const TextLine &line) {
    const auto band = gameBox(frame, .20, 0., .25, 1.);
    const int y = qRound(line.center().y());
    const int half = std::max(1, qRound(frame.rows * .007));
    const auto strip = band.intersected({band.x(), y - half, band.width(), half * 2});
    if (strip.isEmpty()) return false;
    cv::Mat pale;
    cv::inRange(frame(cv::Rect(strip.x(), strip.y(), strip.width(), strip.height())),
                cv::Scalar(160, 160, 160), cv::Scalar(255, 255, 255), pale);
    return cv::countNonZero(pale) >= strip.width() * strip.height() * .70;
}
std::optional<TextLine> soloDomainButton(TaskContext &context, const QString &weeklyLevel) {
    return readSoloDomainButton(context, weeklyLevel);
}
void Navigation::selectSoloDomain(const QString &weeklyLevel) {
    const auto teamReady = [&] {
        return !soloDomainButton(c_, weeklyLevel) &&
               (challengeButtonText(c_).has_value() ||
                (c_.find("team_start_challenge").has_value() &&
                 matchingText(c_.text(.025, .035, .18, .10, .68),
                              "^(?:[队隊]伍|Team)\\s*[0-9]+$")
                     .has_value()));
    };
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::optional<TextLine> solo;
        bool isTeam = false;
        if (!observe([&] {
                solo = soloDomainButton(c_, weeklyLevel);
                isTeam = !solo && teamReady();
                return solo.has_value() || isTeam;
            }, 4., .15))
            break;
        if (isTeam) return;
        c_.click(*solo, .75);
        if (observe([&] {
                if (teamReady()) return true;
                if (matchingText(c_.text(.22, .40, .78, .57),
                                 "无法获取奖励|無法獲取獎勵|cannot\\s+(?:obtain|claim)\\s+rewards?")
                        .has_value()) {
                    c_.skipConfirm();
                }
                return teamReady();
            }, 4., .2))
            return;
        // Retry only after re-reading the two buttons in the same difficulty page.
    }
    if (c_.diagnostic)
        c_.diagnostic("单人挑战未进入编队", {{"stage", "domain_solo"}});
    throw NavigationFailure("单人挑战后未确认进入编队，已保留现场");
}
bool Navigation::selectBookEntry(int serial, int total, const QVector<int> &structure, bool fromEnd,
                                 const QString &expectedCategory) {
    NavigationBridge b{c_};
    b.structure = structure;
    if (expectedCategory == "wuyin" && serial == total && serial > 0 && !fromEnd) {
        c_.refresh();
        if (matchingText(c_.text(.69, .125, .87, .195, .70),
                         "^(?:合[鸣鳴][筛篩][选選]\\s*[/／]\\s*全部|(?:Sonata\\s*Filter\\s*[/／]\\s*)?All)$")) {
            b.expectedBookCategory = guideCategorySample(c_, expectedCategory);
            if (confirmedCategory(c_.frame, b.expectedBookCategory))
                return b.run(rust::WorkflowMethod::SelectEntry, {double(serial), double(total), 2.})[0] != 0;
            b.expectedBookCategory = {};
        }
    }
    if (c_.browserCapture && (expectedCategory == "zhange" || expectedCategory == "qiangdi")) {
        bookCategory(expectedCategory, .35);
        b.expectedBookCategory = guideCategorySample(c_, expectedCategory);
        if (!confirmedCategory(c_.frame, b.expectedBookCategory))
            throw NavigationFailure("索拉指南未确认目标分类，未选择副本");
    }
    return b.run(rust::WorkflowMethod::SelectEntry, {double(serial), double(total), double(fromEnd)})[0] != 0;
}
} // namespace okww::runtime
