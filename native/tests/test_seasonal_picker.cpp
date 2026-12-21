#include "seasonal_buff_picker.hpp"
#include "raid_planner.hpp"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cstring>
#include <functional>

using namespace okww::seasonal;
using namespace Qt::Literals::StringLiterals;

namespace {
int assertions = 0;
#define CHECK(cond) do {++assertions; if (!(cond)) {qCritical("Failed line %d: %s", __LINE__, #cond);return false;}} while(false)
struct Payload {
    QByteArray data;
    int status = 200;
    int delay = 2;
};
class SimulatedReply final : public QNetworkReply {
  public:
    QByteArray body;
    qsizetype offset = 0;
    SimulatedReply(const QNetworkRequest &request, Payload payload, QObject *parent) : QNetworkReply(parent) {
        setOperation(QNetworkAccessManager::GetOperation);
        setUrl(request.url());
        setRequest(request);
        open(QIODevice::ReadOnly);
        QTimer::singleShot(payload.delay, this, [this,payload] {
            if (isFinished()) return;
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, payload.status);
            if (payload.status == 302) setAttribute(QNetworkRequest::RedirectionTargetAttribute,
                                                    QUrl(u"https://other.invalid/"_s));
            body = payload.data;
            emit readyRead();
            if (!isFinished()) { setFinished(true); emit finished(); }
        });
    }
    void abort() override {
        if (isFinished()) return;
        setError(OperationCanceledError, u"cancelled"_s);
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override { return body.size()-offset + QIODevice::bytesAvailable(); }
    qint64 readData(char *dest, qint64 maxSize) override {
        const auto n = qMin(maxSize, qint64(body.size()-offset));
        if (n <= 0) return -1;
        std::memcpy(dest,body.constData()+offset,size_t(n));
        offset += n;
        return n;
    }
};
class Fake final : public QNetworkAccessManager {
  public:
    QHash<QString,Payload> routes;
    QStringList calls;
    int simultaneous = 0, peak = 0;
    bool isolated = true;
    QNetworkReply *createRequest(Operation op,const QNetworkRequest &r,QIODevice *out) override {
        const auto url = r.url();
        const bool spare = url.host() == u"api.encore.moe";
        const auto prefix = spare ? u"/zh-Hans/"_s : u"/api/zh-Hans/"_s;
        const auto path = url.path().mid(prefix.size());
        const auto key = (spare ? u"fallback/"_s : QString()) + path;
        isolated &= op == GetOperation && !out && url.scheme() == u"https" &&
            (spare || url.host() == u"api-v2.encore.moe") && url.path().startsWith(prefix) &&
            url.query() == u"v=Live" && url.userInfo().isEmpty() && !r.hasRawHeader("Cookie") &&
            !r.hasRawHeader("Authorization") && !r.hasRawHeader("Referer") &&
            r.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() == QNetworkRequest::ManualRedirectPolicy &&
            r.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt() == QNetworkRequest::Manual &&
            r.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt() == QNetworkRequest::Manual;
        calls.append(key);
        auto *reply = new SimulatedReply(r,routes.value(key,Payload{{},404,2}),this);
        ++simultaneous;
        peak = qMax(peak, simultaneous);
        connect(reply,&QNetworkReply::finished,this,[this] { --simultaneous; });
        return reply;
    }
    void sea(int cycle = 44) {
        const auto now = QDateTime::currentDateTimeUtc().toOffsetFromUtc(28800).date();
        const QJsonObject row{{"Season",cycle},{"Name","Season"},{"current",true},
                              {"start",now.addDays(-2).toString(Qt::ISODate)},
                              {"finish",now.addDays(20).toString(Qt::ISODate)}};
        routes["whiwa"]={QJsonDocument(QJsonArray{row,QJsonObject{{"Season",cycle+1},{"current",false}}}).toJson()};
        auto detail = QByteArray(R"({"season":CYCLE,"buffItems":[
             {"itemId":111,"orderIndex":8,"item":{"name":"甲","qualityId":5,"icon":"https://other.invalid/x.webp"}},
             {"itemId":222,"orderIndex":8,"item":{"name":"乙","qualityId":4}},
             {"itemId":333,"orderIndex":7,"item":{"name":"丙","qualityId":4}},
             {"itemId":444,"orderIndex":9,"item":{"name":"丁","qualityId":5}}],
             "stageGroups":[{"buffs":["DO_NOT_STORE"]}]})").replace("CYCLE",QByteArray::number(cycle));
        routes[u"whiwa/%1"_s.arg(cycle)]={detail};
        routes["item/111"]={R"({"Id":111,"Name":"甲","TypeName":"信物","QualityId":5,"AttributesDescription":"最多使用2次","ObtainedShowDescription":"演示甲"})"};
        routes["item/222"]={R"({"Id":222,"Name":"乙","TypeName":"信物","QualityId":4,"ObtainedShowDescription":"演示乙"})"};
        routes["item/333"]={{},500};
        routes["item/444"]={R"({"Id":555,"Name":"丁","TypeName":"信物","QualityId":5,"ObtainedShowDescription":"不应显示"})"};
    }
    void matrix() {
        routes["dpmatrix"]={R"([{"Season":800,"SeasonId":40,"Name":"阶段甲","EndVersion":"A","LevelIds":[7,8]},
                               {"Season":900,"SeasonId":40,"Name":"阶段乙","EndVersion":"B","LevelIds":[9,10]}])"};
        routes["dpmatrix/800"]={R"({"Season":800,"SeasonId":40,"Name":"阶段甲","EndVersion":"A","LevelIds":[7,8],
        "Levels":[{"Id":7,"Name":"协议甲","NewTowerBuffCount":1,"NewTowerBuffs":[
          {"Id":1,"Name":"一","Desc":"选项一"},{"Id":2,"Name":"二","Desc":"选项二"}]},
          {"Id":8,"Name":"协议乙","NewTowerBuffCount":2,"NewTowerBuffs":[
          {"Id":1,"Name":"一","Desc":"另一种一"},{"Id":3,"Name":"三","Desc":"选项三"},{"Id":4,"Name":"四","Desc":"选项四"}]}]})"};
    }
};
bool until(const std::function<bool()> &pred) {
    if (!QTest::qWaitFor(pred, 2500)) return false;
    QTest::qWait(5);
    return true;
}
QString cachePath(const QString &dir, const QString &mode) {
    return dir + u"/cache/seasonal/encore-zh-Hans-Live-v1/"_s + mode + u".json"_s;
}
QJsonObject read(const QString &file) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
bool write(const QString &name, const QJsonObject &obj) {
    QFile f(name);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(QJsonDocument(obj).toJson())>0;
}
bool testTransport() {
    QTemporaryDir root;
    CHECK(root.isValid());
    const auto cache = cachePath(root.path(),"whiwa");
    Fake network;
    network.sea();
    {
        CatalogSync loader(Challenge::Sea,root.path(),nullptr,&network);
        CHECK(network.calls.isEmpty() && !loader.catalog().valid());
        loader.syncIfDue();
        loader.syncIfDue();
        CHECK(loader.busy());
        CHECK(until([&] { return !loader.busy(); }));
        CHECK(loader.catalog().state == State::NetworkReference);
        CHECK(loader.catalog().cycle == 44 && network.calls.size() == 6);
        CHECK(network.peak == 2 && network.simultaneous == 0 && network.isolated);
        const auto &cards = loader.catalog().protocols.front().cards;
        CHECK(cards.size() == 4 && cards[0].describedMaxUses == 2);
        CHECK(cards[0].effect == u"演示甲" && cards[1].effect == u"演示乙");
        CHECK(cards[2].effect.isEmpty() && cards[3].effect.isEmpty() && cards[0].icon.isEmpty());
        CHECK(!loader.message().isEmpty());
        loader.syncIfDue();
        CHECK(!loader.busy() && network.calls.size() == 6);
    }
    const auto original = read(cache);
    CHECK(!original.isEmpty() && !QJsonDocument(original).toJson().contains("DO_NOT_STORE"));
    CHECK(!QJsonDocument(original).toJson().contains("other.invalid"));
    {
        CatalogSync cacheOnly(Challenge::Sea,root.path(),nullptr,&network);
        CHECK(cacheOnly.catalog().state == State::CachedReference);
        CHECK(cacheOnly.catalog().protocols.front().cards[0].describedMaxUses == 2);
        cacheOnly.syncIfDue();
        CHECK(!cacheOnly.busy() && network.calls.size() == 6);
        network.sea(43);
        cacheOnly.refresh();
        CHECK(until([&] { return !cacheOnly.busy(); }));
        CHECK(cacheOnly.catalog().cycle == 44 && read(cache) == original && !cacheOnly.message().isEmpty());
        network.sea(44);
        network.routes["item/111"] = {{},500};
        cacheOnly.refresh();
        CHECK(until([&] { return !cacheOnly.busy(); }));
        CHECK(read(cache) == original && cacheOnly.catalog().protocols.front().cards[0].hasEffect());
        network.routes["whiwa"] = {QByteArray(256*1024+1,'x')};
        cacheOnly.refresh();
        CHECK(until([&] { return !cacheOnly.busy(); }));
        CHECK(read(cache) == original && cacheOnly.catalog().state == State::CachedReference);
        network.routes["whiwa"] = {QByteArray("missing"),302};
        cacheOnly.refresh();
        CHECK(until([&] { return !cacheOnly.busy(); }));
        CHECK(network.calls.last() == u"whiwa" && network.isolated);
    }
    {
        QTemporaryDir restricted;
        Fake limited;
        limited.routes["whiwa"] = {QByteArray("bad"),403};
        CatalogSync first(Challenge::Sea,restricted.path(),nullptr,&limited);
        first.refresh();
        CHECK(until([&] { return !first.busy(); }));
        first.refresh();
        CHECK(limited.calls.size()==1);
        CatalogSync reopened(Challenge::Sea,restricted.path(),nullptr,&limited);
        reopened.syncIfDue();
        reopened.refresh();
        CHECK(limited.calls.size()==1 && !reopened.message().isEmpty());
    }
    {
        auto aged = original;
        aged["checked"] = QDateTime::currentDateTimeUtc().addSecs(-7*3600).toString(Qt::ISODateWithMs);
        CHECK(write(cache,aged));
        Fake backup;
        backup.sea(45);
        for (const auto &k : backup.routes.keys()) backup.routes[u"fallback/"_s+k] = backup.routes.value(k);
        backup.routes["whiwa"] = {{},503};
        CatalogSync loader(Challenge::Sea,root.path(),nullptr,&backup);
        CHECK(loader.catalog().state == State::CachedReference);
        loader.syncIfDue();
        CHECK(until([&] { return !loader.busy(); }));
        CHECK(loader.catalog().cycle == 45 && backup.isolated);
        CHECK(backup.calls[0] == u"whiwa" && backup.calls[1] == u"fallback/whiwa");
        backup.sea(46);
        backup.routes["whiwa/46"].delay = 400;
        loader.refresh();
        CHECK(until([&] { return backup.calls.last() == u"whiwa/46"; }));
        loader.cancel();
        CHECK(!loader.busy() && backup.simultaneous == 0);
        backup.sea(47);
        loader.refresh();
        CHECK(until([&] { return !loader.busy(); }));
        CHECK(loader.catalog().cycle == 47 && read(cache)["entry"].toObject()["Season"] == 47);
        loader.refresh();
    }
    auto damaged = original;
    damaged["checked"] = QDateTime::currentDateTimeUtc().addDays(10).toString(Qt::ISODateWithMs);
    CHECK(write(cache,damaged));
    CatalogSync broken(Challenge::Sea,root.path(),nullptr,&network);
    CHECK(!broken.catalog().valid());
    const auto window = knownMatrixWindow();
    CHECK(currentPhase({8,9,10},window,window.validFrom) == 9);
    CHECK(currentPhase({8,10},window,window.validFrom) == 0);
    CHECK(currentPhase({8,9,10},window,window.validUntil) == 0);
    CHECK(currentPhase({8,9,10},window,window.validFrom.addSecs(-1)) == 0);
    Fake matrix;
    matrix.matrix();
    CatalogSync manual(Challenge::Matrix,root.path(),nullptr,&matrix);
    manual.refresh();
    CHECK(until([&] { return !manual.busy(); }));
    CHECK(!manual.catalog().valid() && manual.phases().size() == 2 && matrix.calls.size() == 1);
    manual.refresh(12345);
    CHECK(!manual.busy() && matrix.calls.size() == 1);
    manual.refresh(800);
    CHECK(until([&] { return !manual.busy(); }));
    CHECK(manual.catalog().state == State::NeedsConfirmation);
    CHECK(manual.catalog().protocols.size() == 2 && manual.catalog().protocols[1].choiceCount == 2);
    CHECK(manual.catalog().protocols[0].cards.first().key != manual.catalog().protocols[1].cards.first().key);
    CHECK(matrix.calls.last() == u"dpmatrix/800" && matrix.isolated);
    return true;
}
QAbstractButton *button(QWidget &root,const char *id) {
    return root.findChild<QAbstractButton *>(QString::fromLatin1(id));
}
bool click(QWidget &root,const char *id) {
    auto *b = button(root,id);
    if (!b || !b->isEnabled() || !b->isVisible()) return false;
    QTest::mouseClick(b,Qt::LeftButton);
    QCoreApplication::processEvents();
    return true;
}
QRect bounds(QWidget &root,const char *id) {
    auto *b = button(root,id);
    return b ? QRect(b->mapTo(&root,QPoint()),b->size()) : QRect();
}
QString selected(const QJsonObject &plan, const QString &mode, const QString &slot) {
    auto a = plan[mode].toObject()["choices"].toObject()[slot].toArray();
    return a.isEmpty() ? QString() : a.at(0).toObject()["key"].toString();
}
bool testPicker() {
    QTemporaryDir root;
    CHECK(root.isValid());
    Fake network;
    network.sea();
    network.matrix();
    QJsonObject original{{"manual_index",3}, {"other",QJsonArray{1,2,3}},
                         {"whiwa",QJsonObject{{"unknown","keep"}}}};
    QJsonObject saved;
    {
        BuffPicker panel(Challenge::Sea,root.path(),original,{}, {},nullptr,&network);
        panel.resize(920,654);
        panel.show();
        CHECK(until([&] { return button(panel,"buffCard_111") != nullptr; }));
        auto apply = bounds(panel,"buffApply"), refresh = bounds(panel,"buffRefresh");
        CHECK(click(panel,"buffCard_111"));
        CHECK(button(panel,"buffCard_111")->isChecked());
        CHECK(click(panel,"buffTab1"));
        CHECK(!button(panel,"buffCard_111")->isChecked());
        CHECK(click(panel,"buffCard_111"));
        CHECK(click(panel,"buffCard_222"));
        CHECK(!button(panel,"buffCard_111")->isChecked() && button(panel,"buffCard_222")->isChecked());
        CHECK(click(panel,"buffCard_222"));
        CHECK(!button(panel,"buffCard_222")->isChecked());
        CHECK(click(panel,"buffCard_222"));
        CHECK(click(panel,"buffTab0"));
        CHECK(button(panel,"buffCard_111")->isChecked() && !button(panel,"buffCard_222")->isChecked());
        CHECK(bounds(panel,"buffApply")==apply && bounds(panel,"buffRefresh")==refresh);
        CHECK(click(panel,"buffAutomatic"));
        CHECK(!button(panel,"buffAutomatic")->isChecked());
        CHECK(click(panel,"buffApply"));
        saved = panel.resultDraft();
        CHECK(panel.result()==QDialog::Accepted && saved["manual_index"] == 3 && saved["other"] == original["other"]);
        CHECK(saved["whiwa"].toObject()["unknown"] == u"keep"_s);
        CHECK(selected(saved,"whiwa","default/upper") == u"whiwa:44:111");
        CHECK(selected(saved,"whiwa","default/lower") == u"whiwa:44:222");
    }
    {
        const auto n = network.calls.size();
        BuffPicker panel(Challenge::Sea,root.path(),saved,{}, {},nullptr,&network);
        panel.show();
        CHECK(until([&] { return button(panel,"buffCard_111") != nullptr; }));
        CHECK(button(panel,"buffCard_111")->isChecked() && network.calls.size()==n);
        CHECK(!button(panel,"buffAutomatic")->isChecked());
        CHECK(click(panel,"buffClear"));
        CHECK(!button(panel,"buffCard_111")->isChecked());
        CHECK(click(panel,"buffCancel"));
        CHECK(panel.result() == QDialog::Rejected && panel.resultDraft() == saved && saved["manual_index"] == 3);
    }
    {
        BuffPicker panel(Challenge::Sea,root.path(),saved,{}, {},nullptr,&network);
        panel.show();
        CHECK(until([&] { return button(panel,"buffCard_111") != nullptr; }));
        network.routes["item/111"].data.replace("演示甲","已修订");
        CHECK(click(panel,"buffRefresh"));
        CHECK(until([&] { return button(panel,"buffRefresh")->isEnabled(); }));
        CHECK(!button(panel,"buffCard_111")->isChecked());
        CHECK(panel.findChild<QLabel *>("buffSelected")->accessibleName().contains(u"待核对"));
        CHECK(click(panel,"buffCard_111"));
        CHECK(button(panel,"buffCard_111")->isChecked());
        network.sea(45);
        CHECK(click(panel,"buffRefresh"));
        CHECK(until([&] { return button(panel,"buffRefresh")->isEnabled(); }));
        CHECK(!button(panel,"buffCard_111")->isChecked());
        CHECK(click(panel,"buffCard_222"));
        CHECK(click(panel,"buffApply"));
        auto updated=panel.resultDraft();
        CHECK(selected(updated,"whiwa","default/upper") == u"whiwa:45:222");
        CHECK(selected(updated,"whiwa","default/lower") == u"whiwa:44:222");
    }
    {
        const QList<TeamScope> teams{{"team1",u"队伍一"_s},{"team2",u"队伍二"_s}};
        BuffPicker panel(Challenge::Matrix,root.path(),saved,teams,"team2",nullptr,&network);
        panel.resize(920,654);
        panel.show();
        auto *phase = panel.findChild<QComboBox *>("buffPhase");
        auto *team = panel.findChild<QComboBox *>("buffTeam");
        CHECK(until([&] { return phase && phase->count()==3 && phase->isEnabled(); }));
        CHECK(team && team->currentData().toString() == u"team2");
        CHECK(button(panel,"buffCard_1") == nullptr);
        const auto apply = bounds(panel,"buffApply");
        phase->setCurrentIndex(phase->findData(800));
        phase->activated(phase->currentIndex());
        CHECK(until([&] { return button(panel,"buffCard_1")!=nullptr; }));
        CHECK(!button(panel,"buffCard_1")->isEnabled());
        CHECK(click(panel,"buffVerify"));
        CHECK(click(panel,"buffCard_1"));
        CHECK(click(panel,"buffTab1"));
        if (!button(panel,"buffCard_1")->isEnabled()) CHECK(click(panel,"buffVerify"));
        CHECK(!button(panel,"buffCard_1")->isChecked());
        CHECK(click(panel,"buffCard_1"));
        CHECK(click(panel,"buffCard_3"));
        CHECK(!button(panel,"buffCard_4")->isEnabled());
        CHECK(click(panel,"buffCard_1"));
        CHECK(button(panel,"buffCard_4")->isEnabled());
        CHECK(click(panel,"buffCard_4"));
        team->setCurrentIndex(0);
        CHECK(!button(panel,"buffCard_3")->isChecked() && !button(panel,"buffCard_4")->isChecked());
        CHECK(click(panel,"buffCard_1"));
        CHECK(bounds(panel,"buffApply")==apply);
        CHECK(click(panel,"buffApply"));
        const auto plan = panel.resultDraft();
        CHECK(plan["whiwa"] == saved["whiwa"]);
        CHECK(selected(plan,"dpmatrix","team2/7") == u"dpmatrix:800:7:1");
        CHECK(selected(plan,"dpmatrix","team1/8") == u"dpmatrix:800:8:1");
        CHECK(plan["dpmatrix"].toObject()["choices"].toObject()["team2/8"].toArray().size() == 2);
        CHECK(plan["manual_index"] == 3 && network.isolated);
    }
    {
        QTemporaryDir profile;
        Fake rotated;
        rotated.matrix();
        auto next = rotated.routes["dpmatrix/800"].data;
        next.replace("800","900").replace("阶段甲","阶段乙").replace("\"A\"","\"B\"");
        next.replace("[7,8]","[9,10]").replace("\"Id\":7","\"Id\":9").replace("\"Id\":8","\"Id\":10");
        rotated.routes["dpmatrix/900"] = {next};
        BuffPicker panel(Challenge::Matrix,profile.path(),{}, {}, {},nullptr,&rotated);
        panel.preferProtocol(u"协议乙"_s);
        panel.show();
        auto *phase = panel.findChild<QComboBox *>("buffPhase");
        CHECK(until([&] { return phase && phase->count()==3 && phase->isEnabled(); }));
        auto switchPhase = [&](int n) {
            phase->setCurrentIndex(phase->findData(n));
            phase->activated(phase->currentIndex());
            return until([&] { return !rotated.calls.isEmpty() && rotated.calls.last()==u"dpmatrix/%1"_s.arg(n)
                    && !rotated.simultaneous && phase->isEnabled() && phase->currentData().toInt()==n; });
        };
        CHECK(switchPhase(800) && button(panel,"buffTab1")->isChecked());
        CHECK(switchPhase(900) && button(panel,"buffTab1")->isChecked());
        CHECK(button(panel,"buffCard_3") && button(panel,"buffCard_3")->property("referenceKey").toString()==u"dpmatrix:900:10:3");
        CHECK(click(panel,"buffTab0"));
        CHECK(switchPhase(800) && button(panel,"buffTab0")->isChecked());
        rotated.routes["dpmatrix/900"].data.replace("协议甲","新协议");
        CHECK(switchPhase(900));
        CHECK(!button(panel,"buffTab0")->isChecked() && !button(panel,"buffTab1")->isChecked());
        CHECK(!button(panel,"buffCard_1") && click(panel,"buffTab0"));
        CHECK(button(panel,"buffCard_1") && button(panel,"buffCard_1")->property("referenceKey").toString()==u"dpmatrix:900:9:1");
        panel.reject();
    }
    {
        QTemporaryDir blank;
        Fake slow;
        slow.sea();
        slow.routes["whiwa"].delay = 300;
        {
            BuffPicker panel(Challenge::Sea,blank.path(),{}, {}, {}, nullptr,&slow);
            panel.show();
            CHECK(until([&] {return slow.simultaneous==1;}));
            panel.reject();
            CHECK(slow.simultaneous==0);
        }
        QTest::qWait(10);
        CHECK(!QFile::exists(cachePath(blank.path(),"whiwa")));
    }
    return true;
}

bool modal(QWidget &parent, const char *trigger, const std::function<bool(QDialog &)> &fn) {
    QTimer timer;
    timer.setSingleShot(true);
    bool ok = false;
    QObject::connect(&timer, &QTimer::timeout, &parent, [&] {
        auto *win = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!win || win == &parent) return;
        if (win->objectName() == u"seasonalBuffPicker") ok = fn(*win);
        if (win->isVisible()) win->reject();
    });
    timer.start(20);
    return click(parent,trigger) && ok;
}
bool testRaidPlanner() {
    using namespace okww::runtime::raid;
    using okww::aurora::RaidPlanner;
    QTemporaryDir root;
    CHECK(root.isValid());
    QWidget host;
    host.show();
    Fake network;
    network.sea();
    network.matrix();
    network.routes["dpmatrix/800"].data.replace("协议甲","稳态协议").replace("协议乙","奇点扩张");
    {
        CatalogSync sea(Challenge::Sea,root.path(),nullptr,&network);
        sea.refresh();
        CHECK(until([&] { return !sea.busy() && sea.catalog().valid(); }));
        CatalogSync matrix(Challenge::Matrix,root.path(),nullptr,&network);
        matrix.refresh();
        CHECK(until([&] { return !matrix.busy() && !matrix.phases().isEmpty(); }));
        matrix.refresh(800);
        CHECK(until([&] { return !matrix.busy() && matrix.catalog().valid(); }));
    }
    // The real modal below has no injected transport. Exercise it behind the same hard
    // network boundary as review builds, even if the seeded cache expires during a test.
    qApp->setProperty("offlineReview",true);
    CHECK(CatalogSync::offlineOnly());
    {
        QTemporaryDir blank;
        CHECK(blank.isValid());
        Fake isolated;
        isolated.sea();
        CatalogSync locked(Challenge::Sea,blank.path(),nullptr,&isolated);
        locked.syncIfDue();
        locked.refresh();
        CHECK(!locked.busy() && isolated.calls.isEmpty() && !locked.message().isEmpty());
        BuffPicker dialog(Challenge::Sea,blank.path(),{}, {}, {},nullptr,&isolated);
        dialog.show();
        CHECK(until([&] { return dialog.isVisible(); }));
        CHECK(!button(dialog,"buffAutomatic")->isEnabled() && !button(dialog,"buffRefresh")->isEnabled());
        CHECK(!button(dialog,"buffAutomatic")->isChecked() && isolated.calls.isEmpty());
        CHECK(!QFile::exists(cachePath(blank.path(),"whiwa")));
        dialog.reject();
    }
    QJsonArray roles;
    for (int i=0;i<6;++i) {
        const auto id = QString(QChar(u'A'+i));
        roles.append(QJsonObject{{"id",id},{"name",id},{"role",0}});
    }
    const Directory people(roles);
    const auto store = [](const QJsonArray &,QString &) { return true; };
    Plan sea("WastesTask");
    sea.cycle = "Manual-1";
    sea.tokens = {"Upper","Lower"};
    sea.tokenSlots = {2,4};
    const auto before = sea.encode();
    CHECK(!before.contains(u"seasonalRefs") && Plan::read(sea.mode,before).encode() == before);
    QJsonObject seaCfg{{planKey,before},{"Upper Half Team","A,B,C"},{"Lower Half Team","D,E,F"},{"Target Zone","Regen"}};
    {
        RaidPlanner editor(&host,sea.mode,people,seaCfg,{},store,root.path(),1);
        editor.show();
        CHECK(until([&] { return editor.isVisible(); }));
        const auto geometry = bounds(editor,"raidApply");
        CHECK(modal(editor,"raidPickToken1",[](QDialog &picker) {
            CHECK(button(picker,"buffTab1")->isChecked());
            CHECK(!button(picker,"buffAutomatic")->isEnabled() && !button(picker,"buffRefresh")->isEnabled());
            CHECK(click(picker,"buffCard_111"));
            return click(picker,"buffCancel");
        }));
        CHECK(editor.resultData()==before);
        CHECK(modal(editor,"raidPickToken1",[](QDialog &picker) {
            CHECK(button(picker,"buffTab1")->isChecked());
            CHECK(click(picker,"buffCard_222"));
            return click(picker,"buffApply");
        }));
        CHECK(bounds(editor,"raidApply")==geometry);
        CHECK(editor.findChild<QLineEdit *>("raidToken1")->text()==u"乙");
        CHECK(editor.findChild<QLineEdit *>("raidToken0")->text()==u"Upper");
        CHECK(editor.findChild<QSpinBox *>("raidTokenSlot1")->value()==4);
        CHECK(modal(editor,"raidPickToken0",[](QDialog &picker) {
            CHECK(button(picker,"buffTab0")->isChecked());
            CHECK(click(picker,"buffCard_111"));
            return click(picker,"buffApply");
        }));
        CHECK(click(editor,"raidApply"));
        sea = Plan::read(sea.mode,editor.resultData());
        CHECK(sea.error.isEmpty() && sea.cycle==u"Manual-1" && sea.tokens[0]==u"甲" && sea.tokens[1]==u"乙");
        CHECK(sea.tokenSlots[0]==2 && sea.tokenSlots[1]==4);
        CHECK(selected(sea.seasonal,"whiwa","default/lower")==u"whiwa:44:222");
        CHECK(selected(sea.seasonal,"whiwa","default/upper")==u"whiwa:44:111");
        CHECK(seaCfg[planKey].toString()==before);
    }
    {
        seaCfg[planKey]=sea.encode();
        RaidPlanner restored(&host,sea.mode,people,seaCfg,{},store,root.path());
        restored.show();
        CHECK(until([&] { return restored.isVisible(); }));
        CHECK(restored.resultData()==sea.encode());
        CHECK(modal(restored,"raidPickToken0",[](QDialog &picker) {
            CHECK(button(picker,"buffCard_111")->isChecked());
            return click(picker,"buffCancel");
        }));
        auto *name = restored.findChild<QLineEdit *>("raidToken0");
        name->selectAll();
        QTest::keyClicks(name,"Manual");
        auto edited = Plan::read(sea.mode,restored.resultData());
        CHECK(edited.tokens[0]==u"Manual" && selected(edited.seasonal,"whiwa","default/upper").isEmpty());
        CHECK(selected(edited.seasonal,"whiwa","default/lower")==u"whiwa:44:222");
        CHECK(click(restored,"raidCancel"));
    }
    Plan matrix("MatrixTask");
    matrix.cycle = "Manual-2";
    matrix.circuit = 3;
    matrix.byTeam[1] = 2;
    matrix.byRound[0] = 4;
    matrix.limits["A"] = 2;
    const auto legacy = matrix.encode();
    CHECK(Plan::read(matrix.mode,legacy).encode()==legacy && !legacy.contains(u"seasonalRefs"));
    const auto oldTeams = u"A,B,C;D,E,F"_s;
    const auto newTeams = u"D,E,F;A,B,C"_s;
    matrix.seasonal = {{"dpmatrix",QJsonObject{{"auto_refresh",false}}}};
    QJsonObject matrixCfg{{planKey,matrix.encode()},{"Team List",oldTeams},{"Run Stable Protocol",false}};
    {
        RaidPlanner editor(&host,matrix.mode,people,matrixCfg,{},store,root.path(),1);
        editor.show();
        CHECK(until([&] { return editor.isVisible(); }));
        const auto geometry = bounds(editor,"raidApply");
        CHECK(modal(editor,"raidPickCircuits",[](QDialog &picker) {
            CHECK(button(picker,"buffTab1")->isChecked() && button(picker,"buffTab1")->text()==u"奇点扩张");
            CHECK(picker.findChild<QComboBox *>("buffTeam")->currentData().toString()==u"team1");
            CHECK(click(picker,"buffVerify"));
            CHECK(click(picker,"buffCard_3"));
            return click(picker,"buffApply");
        }));
        CHECK(bounds(editor,"raidApply")==geometry);
        CHECK(click(editor,"raidApply"));
        matrix = Plan::read(matrix.mode,editor.resultData());
        CHECK(matrix.error.isEmpty() && matrix.circuit==3 && matrix.byTeam[1]==2 && matrix.byRound[0]==4);
        CHECK(matrix.circuitAt(0)==4 && matrix.circuitAt(1)==2 && matrix.limits.value("A")==2);
        CHECK(selected(matrix.seasonal,"dpmatrix","team1/8")==u"dpmatrix:800:8:3");
        auto originalNumbers=matrix;
        originalNumbers.seasonal = {};
        CHECK(originalNumbers.encode()==legacy);
    }
    {
        matrixCfg[planKey]=matrix.encode();
        matrixCfg["Run Stable Protocol"]=true;
        RaidPlanner restored(&host,matrix.mode,people,matrixCfg,{},store,root.path(),0);
        restored.show();
        CHECK(until([&] { return restored.isVisible(); }));
        CHECK(restored.resultData()==matrix.encode());
        CHECK(modal(restored,"raidPickCircuits",[](QDialog &picker) {
            CHECK(button(picker,"buffTab0")->isChecked() && button(picker,"buffTab0")->text()==u"稳态协议");
            CHECK(!picker.findChild<QComboBox *>("buffPhase")->isEnabled());
            CHECK(picker.findChild<QComboBox *>("buffTeam")->currentData().toString()==u"team0");
            CHECK(click(picker,"buffVerify"));
            CHECK(click(picker,"buffCard_1"));
            return click(picker,"buffApply");
        }));
        CHECK(click(restored,"raidApply"));
        matrix=Plan::read(matrix.mode,restored.resultData());
        CHECK(selected(matrix.seasonal,"dpmatrix","team0/7")==u"dpmatrix:800:7:1");
        CHECK(selected(matrix.seasonal,"dpmatrix","team1/8")==u"dpmatrix:800:8:3");
    }
    const QJsonObject move{{"op","move"},{"from",1},{"to",0},{"expected",oldTeams}};
    const auto moved = editMatrix(matrix.encode(),oldTeams,newTeams,move);
    CHECK(moved.has_value());
    auto swapped = Plan::read(matrix.mode,*moved);
    CHECK(swapped.byTeam[0]==2 && swapped.byRound[0]==4 && swapped.circuitAt(0)==4);
    CHECK(selected(swapped.seasonal,"dpmatrix","team0/8")==u"dpmatrix:800:8:3");
    CHECK(selected(swapped.seasonal,"dpmatrix","team1/7")==u"dpmatrix:800:7:1");
    CHECK(selected(swapped.seasonal,"dpmatrix","team1/8").isEmpty());
    CHECK(remapMatrix(matrix.encode(),oldTeams,newTeams)==*moved);
    const QJsonObject drop{{"op","remove"},{"from",0},{"expected",newTeams}};
    const auto removed=editMatrix(*moved,newTeams,"A,B,C",drop);
    CHECK(removed.has_value());
    auto reduced=Plan::read(matrix.mode,*removed);
    CHECK(selected(reduced.seasonal,"dpmatrix","team0/7")==u"dpmatrix:800:7:1");
    CHECK(selected(reduced.seasonal,"dpmatrix","team0/8").isEmpty());
    CHECK(reduced.byTeam[0]==0 && reduced.byRound[0]==4 && reduced.circuitAt(1)==3);
    const auto kept = upgradeSnapshot(matrix.mode,matrixCfg);
    CHECK(kept[planKey] == matrixCfg[planKey]);
    CHECK(!matrix.encode().contains(u"演示") && !matrix.encode().contains(u"https://"));
    return true;
}

bool liveReferenceTest(const QString &folder){
    using namespace okww::runtime::raid;
    Fake net;
    const auto file=[&](const QString &name){
        QFile f(folder+"/"+name+".json");if(!f.open(QIODevice::ReadOnly))return QByteArray{};
        return f.readAll();
    };
    net.routes["whiwa"]={file("whiwa")};
    net.routes["whiwa/24"]={file("whiwa-24")};net.routes["whiwa/0"]={file("whiwa-0")};
    for(const auto &route:{QString("whiwa/24"),QString("whiwa/0")}){
        auto rows=QJsonDocument::fromJson(net.routes[route].data).object()["buffItems"].toArray();
        for(const auto &r:rows){
            const auto id=QString::number(r.toObject()["itemId"].toInt());
            net.routes["item/"+id]={file("item-"+id)};
        }
    }
    const auto root=QDir(folder).absoluteFilePath("verified-cache");
    qApp->setProperty("offlineReview",false);
    {
        CatalogSync sea(Challenge::Sea,root,nullptr,&net);sea.refresh();
        CHECK(until([&]{return !sea.busy();}));
        CHECK(sea.catalog().valid()&&sea.catalog().cycle==24);
        CHECK(sea.catalog().protocols[0].cards.size()==21);
        CHECK(net.calls.count("whiwa/0")==1&&net.calls.count("whiwa/24")==1);
        CHECK(std::count_if(net.calls.begin(),net.calls.end(),[](const QString &v){return v.startsWith("item/");})==21);
    }
    qApp->setProperty("offlineReview",true);
    CatalogSync cache(Challenge::Sea,root);
    CHECK(cache.catalog().valid()&&cache.catalog().protocols[0].cards.size()==21);
    for(const auto &card:cache.catalog().protocols[0].cards)CHECK(card.hasEffect()&&(card.unlimited||card.describedMaxUses==2));
    {
        QWidget parent;
        okww::aurora::WastesPriority dialog(&parent,root,9,0,{},{});dialog.show();
        auto *rows=dialog.findChild<QListWidget *>("wastesRankAll");
        auto *order=dialog.findChild<QListWidget *>("wastesRankOrder");
        CHECK(until([&]{return rows&&rows->count()==21&&order&&order->count()==0;}));
        CHECK(!button(dialog,"wastesRankRefresh")->isEnabled());
        auto *details=dialog.findChild<QPlainTextEdit*>("wastesRankDetails");
        CHECK(details && !details->toPlainText().isEmpty() && details->height()>=75);
        CHECK(rows->geometry().bottom()<details->geometry().top());
        CHECK(details->geometry().bottom()<button(dialog,"wastesRankAdd")->geometry().top());
        for(int i=0;i<rows->count();++i){
            rows->setCurrentRow(i);
            CHECK(button(dialog,"wastesRankAdd")->isEnabled());
            CHECK(click(dialog,"wastesRankAdd"));
            CHECK(order->count()==i+1);
        }
        CHECK(dialog.inventory().golden[0]=="那倒映彼方的明镜");
        CHECK(dialog.inventory().affinity[0]==5);
        const auto before=dialog.priorities();CHECK(before.size()==21);
        order->setCurrentRow(1);CHECK(click(dialog,"wastesRankUp"));
        CHECK(dialog.priorities()[0]==before[1]);
        CHECK(click(dialog,"wastesRankDown")&&dialog.priorities()==before);
        CHECK(click(dialog,"wastesRankRemove")&&order->count()==20);
        auto *filter=dialog.findChild<QLineEdit *>("wastesRankSearch");CHECK(filter);
        filter->setText("令旗");int count=0;
        for(int i=0;i<rows->count();++i)if(!rows->item(i)->isHidden())++count;
        CHECK(count==3);
        dialog.reject();
    }
    {
        QWidget host;host.show();
        Plan sea("WastesTask");sea.wastes=sea::Stages{};
        const QJsonObject cfg{{planKey,sea.encode()}};
        const auto store=[](const QJsonArray&,QString&){return true;};
        okww::aurora::RaidPlanner parent(&host,sea.mode,Directory{},cfg,{},store,root);
        parent.show();CHECK(until([&]{return parent.isVisible();}));
        auto edit=[&](int side,bool commit){
            bool success=false;
            QTimer::singleShot(20,&parent,[&]{
                auto *dlg=qobject_cast<QDialog*>(qApp->activeModalWidget());
                if(!dlg||dlg==&parent)return;
                auto *rows=dlg->findChild<QListWidget *>("wastesRankAll");
                if(rows&&rows->count()==21){
                    rows->setCurrentRow(side);
                    success=click(*dlg,"wastesRankAdd");
                    rows->setCurrentRow(3+side);
                    success=success&&click(*dlg,"wastesRankAdd")&&click(*dlg,commit?"wastesRankDone":"wastesRankCancel");
                }
                if(dlg->isVisible())dlg->reject();
            });
            return click(parent,side?"wastesPriority1":"wastesPriority0")&&success;
        };
        CHECK(edit(0,false));CHECK(parent.resultData()==sea.encode());
        CHECK(edit(0,true));CHECK(edit(1,true));CHECK(click(parent,"raidApply"));
        auto loaded=Plan::read(sea.mode,parent.resultData());CHECK(loaded.error.isEmpty()&&loaded.wastes);
        CHECK(loaded.wastes->rows[8][0].priority==QStringList({"gold1","seal"}));
        CHECK(loaded.wastes->rows[8][1].priority==QStringList({"gold2","contract"}));
        CHECK(loaded.wastes->rows[9][0].priority.isEmpty());
        CHECK(loaded.wastes->inventory.golden[1]=="那灵感涌现的巧技");
        CHECK(loaded.wastes->inventory.affinity[1]==1);
    }
    return true;
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc,argv);
    QApplication::setStyle("Fusion");
    if (argc==2&&!liveReferenceTest(app.arguments().at(1)))return 1;
    qApp->setProperty("offlineReview",false);
    if (!testTransport() || !testPicker() || !testRaidPlanner()) return 1;
    qInfo("PASS: %d transport/cache/picker checks (Qt %s)",assertions,qVersion());
    return 0;
}
