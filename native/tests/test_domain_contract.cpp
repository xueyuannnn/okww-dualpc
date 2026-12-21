#include "domain_replay.hpp"
#include <QtTest>
using namespace okww::runtime;
class DomainContracts : public QObject {
    Q_OBJECT
  private slots:
    void tacetCountdownUsesTheInGameTimerText() {
        QVERIFY(tacetCountdownVisible({{"G04:19:40", {}, .95}}));
        QVERIFY(tacetCountdownVisible({{"04：19：40", {}, .95}}));
        QVERIFY(tacetCountdownVisible({{"G 04 : 19 . 40", {}, .88}}));
        QVERIFY(!tacetCountdownVisible({{"01:23", {}, .99}}));
        QVERIFY(!tacetCountdownVisible({{"确认离开", {}, .99}, {"119", {}, .95}, {"4/20", {}, .95}}));
    }
    void tacetContinuesTheSameRoundBeforeSeekingRewards() {
        const auto attempt = domain_test::trace(3, true, 1);
        QVERIFY2(attempt["error"].toString().isEmpty(), qPrintable(attempt["error"].toString()));
        QStringList sequence;
        for (const auto &entry : attempt["events"].toArray()) {
            const auto event = entry.toObject();
            const auto op = event["op"].toString();
            if (op == "combat" || op == "treasure" || op == "claim") sequence.append(op);
        }
        QCOMPARE(sequence, (QStringList{"combat", "combat", "treasure", "claim"}));
        const auto unresolved = domain_test::trace(3, true, -1);
        QCOMPARE(unresolved["error"].toString(), QString("未能重获目标"));
        for (const auto &entry : unresolved["events"].toArray()) {
            const auto op = entry.toObject()["op"].toString();
            QVERIFY(op != "treasure" && op != "claim" && op != "key");
        }
    }
    void flow_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 1024; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void flow() {
        QFETCH(int, scene);
        auto expected = domain_test::trace(scene, false);
        const auto actual = domain_test::trace(scene, true);
        // Counted tasks now keep the guide open between the stamina read and
        // farm entry. All resource, combat, reward and recovery events remain exact.
        auto events=expected["events"].toArray();
        for(int i=events.size()-2;i>0;--i)
            if(events[i].toObject()["op"]=="main" && events[i-1].toObject()["op"]=="stamina" &&
               events[i+1].toObject()["op"]=="scope_enter")events.removeAt(i);
        expected["events"]=events;
        QVERIFY2(actual == expected,
                 qPrintable(
                     QString::fromUtf8(QJsonDocument(QJsonObject{{"expected", expected}, {"actual", actual}})
                                           .toJson(QJsonDocument::Compact))));
    }
    void counts_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 512; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void counts() {
        QFETCH(int, scene);
        const int counts[]{-1, 0, 1, 5, 100000, 100001};
        const int total = (scene / 3) % 300 - 1, cost = (scene / 7) % 80 - 1, requested = counts[scene % 6];
        QString a, b;
        int expected = 0, actual = 0;
        try {
            expected = domain_test::domainCountLimit(requested, total, cost);
        } catch (const std::exception &e) {
            a = QString::fromUtf8(e.what());
        }
        try {
            actual = domainCountLimit(requested, total, cost);
        } catch (const std::exception &e) {
            b = QString::fromUtf8(e.what());
        }
        QCOMPARE(a, b);
        QCOMPARE(actual, expected);
        for (int kind = -1; kind < 4; ++kind)
            QCOMPARE(domainCost(DomainKind(kind)), domain_test::domainCost(domain_test::DomainKind(kind)));
    }
};
QTEST_GUILESS_MAIN(DomainContracts)
#include "test_domain_contract.moc"
