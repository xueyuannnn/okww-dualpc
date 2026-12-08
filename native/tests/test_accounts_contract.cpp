#include "reference_accounts.hpp"
#include "workflow_scene_replay.hpp"
#include <QtTest>
using namespace okww;
using namespace okww::runtime;
namespace {
enum AccountScenario {
    CloseBlocked = 64,
    AccountChanged = 128,
    AccountListUnreadable = 256,
    SelectorReplay = 512,
    LimitTwo = 1024,
    IndependentConfig = 2048,
    StaminaCubes = 4096,
    CurrentAccountUnreadable = 8192,
    DailyFailed = 16384,
    WrongAccountOnSelect = 32768,
    WrongAccountAfterLogout = 65536,
};

template <class AccountTask> QJsonObject trace(int scene) {
    Scenes s({640, 360});
    s.profile.set("Monthly Card Config", "Check Monthly Card", false);
    s.profile.set("Task Recovery", "Recovery Retry Limit", 1);
    s.profile.set("MultiAccountDailyTask", "Maximum Accounts", scene & LimitTwo ? 2 : scene & 4 ? 1 : 20);
    s.profile.set("MultiAccountDailyTask", "Account List Pages", 1 + scene % 3);
    s.profile.set("MultiAccountDailyTask", "Independent Account Config", bool(scene & IndependentConfig));
    s.profile.set("DailyTask", "Use Stamina Cubes for Daily", bool(scene & StaminaCubes));
    s.frame("menu", {"esc_setting"});
    s.frame("confirm-logout", {"confirm_btn_hcenter_vcenter"});
    s.frame("account-login", {});
    s.frame("account-list", {});
    const int count = 1 + scene % 4;
    QStringList names;
    for (int i = 0; i < count; ++i)
        names.append(QString(" User%1****@M0IL.Con ").arg(i));
    int current = 0, completed = 0, scroll = 0, logouts = 0, logins = 0;
    qsizetype inputCountAtMismatch = -1;
    QJsonArray dailyAccounts;
    const auto loginWords = [&] {
        s.words["account-login"] = {s.word(names[current], .4, .42, .2),
                                    s.word(scene & 8 ? "Log In" : "登录", .45, scene & 4 ? .56 : .68)};
        if (scene & SelectorReplay) {
            // OCR positions from the closed NV12 frame and the earlier DXGI
            // dropdown capture. Use synthetic account text for both replays.
            s.words["account-login"] = {s.word(names[current], .383, .434, .130, .037),
                                        s.word(scene & 8 ? "Sign In" : "登录", .478, .546, .044, .043),
                                        s.word("登入", .933, .450, .023, .029),
                                        s.word("其他登录方式", .444, .645, .112, .043)};
        }
        if (scene & CurrentAccountUnreadable)
            s.words["account-login"].removeFirst();
    };
    loginWords();
    for (int i = count - 1; i >= 0; --i)
        s.words["account-list"].append(s.word(names[i], .4, .3 + i * .08, .2));
    if (scene & 16)
        s.words["account-list"].append(s.word("not an account", .2, .2));
    QJsonArray reads, notes;
    s.c.info = [&](QString k, QString v) { notes.append(QJsonArray{k, v}); };
    s.textOverride = [&](QRect area, QVector<TextLine> values) {
        reads.append(QJsonArray{s.scene, area.x(), area.y(), area.width(), area.height()});
        if (s.scene == "account-list" && completed == 2 && (scene & AccountListUnreadable))
            values.clear();
        else if (s.scene == "account-list" && completed == 2 && (scene & SelectorReplay)) {
            values.clear();
            for (const auto &word : {s.word(names[current], .384, .436, .128, .032),
                                     s.word("登入", .933, .450, .022, .031),
                                     s.word("其他登录方式", .446, .655, .109, .031)}) {
                if (area.contains(word.center().toPoint()))
                    values.append(word);
            }
        }
        return values;
    };
    s.action = [&](QJsonObject event) {
        if (s.keyUp(event, Input::keyCode("esc"))) {
            if (s.scene == "world")
                s.scene = "menu";
            else if (s.scene == "account-list" && !(completed == 2 && (scene & CloseBlocked)))
                s.scene = "account-login";
        }
        if (event["op"] == "scroll")
            ++scroll;
        if (!s.leftUp(event))
            return;
        if (s.scene == "menu")
            s.scene = "confirm-logout";
        else if (s.scene == "confirm-logout") {
            ++logouts;
            if ((scene & WrongAccountAfterLogout) && completed == 2 && current == 1) {
                current = 2;
                inputCountAtMismatch = s.events.size();
            }
            loginWords();
            s.scene = "account-login";
        } else if (s.scene == "account-login") {
            const auto &loginButton = s.words["account-login"].at(scene & CurrentAccountUnreadable ? 0 : 1);
            const bool login = loginButton.box.contains(s.pointer);
            if (login)
                ++logins;
            s.scene = login ? "world" : "account-list";
        } else if (s.scene == "account-list") {
            if (s.words["account-login"].front().box.contains(s.pointer)) {
                if (completed == 2 && (scene & CloseBlocked))
                    return;
                if (completed == 2 && (scene & AccountChanged)) {
                    current = 0;
                    loginWords();
                }
            } else {
                current = std::clamp(int(std::round((double(s.pointer.y()) / s.size.height() - .315) / .08)),
                                     0, count - 1);
                if ((scene & WrongAccountOnSelect) && completed == 1 && current == 1) {
                    current = 2;
                    inputCountAtMismatch = s.events.size();
                }
                loginWords();
            }
            s.scene = "account-login";
        }
    };
    s.show("world");
    s.c.task = "MultiAccountDailyTask";
    bool dailyIdentifiedCurrent = false;
    QJsonObject result;
    try {
        AccountTask task(s.c);
        task.run([&] {
            dailyAccounts.append(current);
            if constexpr (std::is_same_v<AccountTask, MultiAccountDaily>) {
                if (scene & (IndependentConfig | StaminaCubes))
                    dailyIdentifiedCurrent = task.activeAccount() == names.front();
            }
            ++completed;
            if (scene & DailyFailed)
                throw std::runtime_error("fixture daily failed");
            if (scene & 32 && completed == 2)
                throw Cancelled{};
        });
        result["error"] = "";
    } catch (const Cancelled &) {
        result["error"] = "cancelled";
    } catch (const std::exception &e) {
        result["error"] = errorText(e);
    }
    QJsonArray events;
    for (auto e : s.events)
        events.append(e);
    result["events"] = events;
    result["daily_accounts"] = dailyAccounts;
    result["input_count_at_mismatch"] = double(inputCountAtMismatch);
    result["notes"] = notes;
    result["reads"] = reads;
    result["completed"] = completed;
    result["current"] = current;
    result["time"] = s.clock.time;
    result["scroll"] = scroll;
    result["logouts"] = logouts;
    result["logins"] = logins;
    result["daily_identified_current"] = dailyIdentifiedCurrent;
    result["scene"] = s.scene;
    result["idle"] = s.input.idle();
    return result;
}
} // namespace
class AccountContracts : public QObject {
    Q_OBJECT
  private slots:
    void cycle_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 2048; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void cycle() {
        QFETCH(int, scene);
        const QStringList names{"User0@mail.CON",    "userO@MAIL.com", "   ",       " A\tB\nC@mail.com ",
                                "甲 乙@example.con", "Masked***",      "***0 .con", "ÜSER@DOMAIN.COM"};
        cv::RNG random(9875 + scene);
        AccountCycle actual;
        reference_accounts::AccountCycle expected;
        for (int i = 0; i < scene % 7; ++i) {
            const auto name = names[random.uniform(0, int(names.size()))];
            QString a, b;
            try {
                actual.complete(name);
            } catch (const std::exception &e) {
                a = errorText(e);
            }
            try {
                expected.complete(name);
            } catch (const std::exception &e) {
                b = errorText(e);
            }
            QCOMPARE(a, b);
            QCOMPARE(actual.count(), expected.count());
        }
        QVector<TextLine> accounts;
        for (int i = 0; i < (scene / 7) % 6; ++i) {
            const auto name = names[random.uniform(0, int(names.size()))];
            accounts.append({name, {10, 20 * i, 100, 10}, .9});
            QCOMPARE(normalizeAccount(name), reference_accounts::normalizeAccount(name));
            QCOMPARE(actual.completed(name), expected.completed(name));
        }
        const auto a = actual.next(accounts), b = expected.next(accounts);
        QCOMPARE(a ? QJsonValue(a->json()) : QJsonValue(), b ? QJsonValue(b->json()) : QJsonValue());
    }
    void lifecycle_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 64; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void lifecycle() {
        QFETCH(int, scene);
        try {
            const auto actual = trace<MultiAccountDaily>(scene);
            if (scene & 4) {
                // The current account completes without visiting the account screen.
                QVERIFY(actual["error"].toString().isEmpty());
                QCOMPARE(actual["completed"].toInt(), 1);
                QCOMPARE(actual["current"].toInt(), 0);
                QCOMPARE(actual["scene"].toString(), QStringLiteral("world"));
                QCOMPARE(actual["logouts"].toInt(), 0);
                QCOMPARE(actual["logins"].toInt(), 0);
                QCOMPARE(actual["scroll"].toInt(), 0);
                QVERIFY(actual["idle"].toBool());
                return;
            }
            const auto expected = trace<reference_accounts::MultiAccountDaily>(scene);
            QVERIFY2(actual == expected,
                     qPrintable(QString::fromUtf8(
                         QJsonDocument(QJsonObject{{"actual", actual}, {"expected", expected}})
                             .toJson(QJsonDocument::Compact))));
        } catch (const std::exception &e) {
            QFAIL(qPrintable(errorText(e)));
        }
    }
    void limitSelectorFailure_data() {
        QTest::addColumn<int>("scene");
        QTest::addColumn<QString>("error");
        QTest::newRow("still-open") << (6 | LimitTwo | CloseBlocked)
                                    << QStringLiteral("已达到账号数量上限，但无法确认账号列表已收起并保留原账号");
        QTest::newRow("wrong-account") << (6 | LimitTwo | AccountChanged)
                                       << QStringLiteral("已达到账号数量上限，但无法确认账号列表已收起并保留原账号");
        QTest::newRow("list-unreadable") << (6 | LimitTwo | AccountListUnreadable)
                                         << QStringLiteral("账号列表不可读，停止切换账号");
        QTest::newRow("single-visible-row-but-open") << (6 | LimitTwo | CloseBlocked | SelectorReplay)
            << QStringLiteral("已达到账号数量上限，但无法确认账号列表已收起并保留原账号");
    }
    void limitSelectorFailure() {
        QFETCH(int, scene);
        QFETCH(QString, error);
        const auto actual = trace<MultiAccountDaily>(scene);
        QCOMPARE(actual["error"].toString(), error);
        QCOMPARE(actual["completed"].toInt(), 2);
        QVERIFY(actual["idle"].toBool());
    }
    void limitSelectorReplay() {
        for (const int scene : {6, 14}) {
            const auto actual = trace<MultiAccountDaily>(scene | LimitTwo | SelectorReplay);
            QVERIFY(actual["error"].toString().isEmpty());
            QCOMPARE(actual["completed"].toInt(), 2);
            QCOMPARE(actual["current"].toInt(), 1);
            QCOMPARE(actual["scene"].toString(), QStringLiteral("account-login"));
            QVERIFY(actual["idle"].toBool());
        }
    }
    void wrongAccountStopsBeforeFurtherInput_data() {
        QTest::addColumn<int>("fault");
        QTest::addColumn<QJsonArray>("expectedDailyAccounts");
        QTest::addColumn<QString>("expectedError");
        QTest::newRow("second-selection-shows-third")
            << int(WrongAccountOnSelect) << QJsonArray{0}
            << QStringLiteral("选择后显示的账号不一致，已停止以免重复执行");
        QTest::newRow("second-logout-shows-third")
            << int(WrongAccountAfterLogout) << QJsonArray{0, 1}
            << QStringLiteral("日常完成后登录框显示的账号发生变化，已停止");
    }
    void wrongAccountStopsBeforeFurtherInput() {
        QFETCH(int, fault);
        QFETCH(QJsonArray, expectedDailyAccounts);
        QFETCH(QString, expectedError);
        // Three saved accounts, with the account limit high enough to allow all three.
        const auto actual = trace<MultiAccountDaily>(2 | fault);
        QCOMPARE(actual["error"].toString(), expectedError);
        QCOMPARE(actual["daily_accounts"].toArray(), expectedDailyAccounts);
        QCOMPARE(actual["logins"].toInt(), int(expectedDailyAccounts.size()) - 1);
        QCOMPARE(actual["logouts"].toInt(), int(expectedDailyAccounts.size()));
        QCOMPARE(actual["scene"].toString(), QStringLiteral("account-login"));
        QCOMPARE(actual["current"].toInt(), 2);
        const auto inputAtMismatch = actual["input_count_at_mismatch"].toInteger();
        QVERIFY(inputAtMismatch > 0);
        QCOMPARE(actual["events"].toArray().size(), inputAtMismatch);
        QVERIFY(actual["idle"].toBool());
    }
    void singleAccountKeepsSession() {
        for (const int options : {0, int(IndependentConfig), int(StaminaCubes)}) {
            const auto actual = trace<MultiAccountDaily>(7 | options);
            QCOMPARE(actual["error"].toString(), QString());
            QCOMPARE(actual["completed"].toInt(), 1);
            QCOMPARE(actual["current"].toInt(), 0);
            QCOMPARE(actual["scene"].toString(), QStringLiteral("world"));
            QCOMPARE(actual["logouts"].toInt(), options != 0 ? 1 : 0);
            QCOMPARE(actual["logins"].toInt(), options != 0 ? 1 : 0);
            QCOMPARE(actual["daily_identified_current"].toBool(), options != 0);
            QJsonArray expectedNotes;
            expectedNotes.append(QJsonArray{"多账号日常", "已完成 1 个账号"});
            QCOMPARE(actual["notes"].toArray(), expectedNotes);
            QVERIFY(actual["idle"].toBool());
        }
    }
    void singleAccountFailurePropagates() {
        const auto noIdentity = trace<MultiAccountDaily>(7 | IndependentConfig | CurrentAccountUnreadable);
        QVERIFY(noIdentity["error"].toString().contains("无法唯一识别登录框当前账号"));
        QCOMPARE(noIdentity["completed"].toInt(), 0);
        QCOMPARE(noIdentity["logins"].toInt(), 0);
        const auto dailyFailed = trace<MultiAccountDaily>(7 | DailyFailed);
        QCOMPARE(dailyFailed["error"].toString(), QStringLiteral("fixture daily failed"));
        QCOMPARE(dailyFailed["logouts"].toInt(), 0);
        QVERIFY(dailyFailed["notes"].toArray().isEmpty());
    }
    void singleAccountReturnWorld_data() {
        QTest::addColumn<QString>("scene");
        QTest::addColumn<bool>("success");
        QTest::addColumn<int>("escapes");
        QTest::newRow("terminal-late-transition") << QString("transition") << true << 1;
        QTest::newRow("terminal-no-heading") << QString("terminal") << true << 1;
        QTest::newRow("already-in-world") << QString("world") << true << 0;
        QTest::newRow("unchanged-world-frame") << QString("frozen") << false << 0;
        QTest::newRow("login-stays-untouched") << QString("login") << false << 0;
        QTest::newRow("unrelated-page-stays-untouched") << QString("other") << false << 0;
    }
    void singleAccountReturnWorld() {
        QFETCH(QString, scene);
        QFETCH(bool, success);
        QFETCH(int, escapes);
        const auto replay = qEnvironmentVariable("OKWW_ACCOUNT_WORLD_REPLAY");
        Scenes s;
        s.frame("terminal", {});
        s.frame("login", {});
        s.frame("other", {});
        s.words["terminal"] = {s.word("活动", .478, .278, .035), s.word("先约电台", .713, .277, .067),
                               s.word("编队", .602, .528, .038), s.word("数据坞", .720, .528, .053)};
        s.words["login"] = {s.word("登录", .48, .54), s.word("其他登录方式", .44, .64)};
        s.words["other"] = {s.word("活动", .47, .28, .05), s.word("编队", .60, .53, .05),
                            s.word("索拉指南", .46, .79, .07)};
        std::unique_ptr<Ocr> ocr;
        if (!replay.isEmpty()) {
            s.frames["terminal"] = readImage(replay + "/dec01-beta109-remote-account-world-proof/capture-frame.png");
            s.frames["world"] = readImage(replay + "/dec01-beta109-card-account-world-proof/capture-frame.png");
            for (const auto &frame : {s.frames["terminal"], s.frames["world"]})
                QVERIFY(!frame.empty() && frame.cols == s.size.width() && frame.rows == s.size.height());
            ocr = std::make_unique<Ocr>(s.root + "/assets/ocr/ppocrv6-small");
            s.textOverride = [&](QRect area, QVector<TextLine> words) {
                if (s.scene == "terminal")
                    return ocr->read(s.frames["terminal"], area, .72);
                return words;
            };
        }
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        s.c.task = "MultiAccountDailyTask";
        s.profile.set("MultiAccountDailyTask", "Maximum Accounts", 1);
        s.profile.set("MultiAccountDailyTask", "Independent Account Config", false);
        s.profile.set("DailyTask", "Use Stamina Cubes for Daily", false);
        s.profile.set("Monthly Card Config", "Check Monthly Card", false);
        if (scene == "frozen")
            s.c.sourceSequence = [] { return uint64_t(7); };
        s.show("world");
        int escapeCount = 0, dailyRuns = 0;
        bool switched = false;
        s.action = [&](QJsonObject event) {
            if (s.keyUp(event, Input::keyCode("esc"))) {
                ++escapeCount;
                if (s.scene == "terminal")
                    s.scene = "world";
            }
        };
        MultiAccountDaily task(s.c);
        QString error;
        try {
            task.run([&] {
                ++dailyRuns;
                if (scene == "transition") {
                    const double switchAt = s.clock.now() + .2;
                    s.clock.tick = [&, switchAt] {
                        if (!switched && s.clock.now() >= switchAt) {
                            switched = true;
                            s.scene = "terminal";
                        }
                    };
                } else if (scene != "frozen") {
                    s.show(scene);
                }
            });
        } catch (const std::exception &e) {
            error = errorText(e);
        }
        QVERIFY2(dailyRuns == 1, qPrintable(error));
        QCOMPARE(escapeCount, escapes);
        QCOMPARE(s.clicks(), 0);
        QVERIFY(s.input.idle());
        if (success) {
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QCOMPARE(s.scene, QString("world"));
        } else {
            QCOMPARE(error, QString("当前账号日常已执行，但未确认回到大世界"));
        }
    }
};
QTEST_GUILESS_MAIN(AccountContracts)
#include "test_accounts_contract.moc"
