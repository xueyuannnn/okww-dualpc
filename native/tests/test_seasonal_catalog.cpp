#include "seasonal_buff_catalog.hpp"
#include "seasonal_catalog_sync.hpp"
#include "runtime/seasonal_intel.hpp"
#include <QTimer>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTextStream>
#include <QTemporaryDir>
#include <QDir>

using namespace okww::seasonal;
namespace {
QByteArray read(const QString& file) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(2097153);
}
int count=0;
#define CHECK(expr) do { ++count; if (!(expr)) { qCritical("Failure %d: %s at %d",count,#expr,__LINE__); return 1; } } while (false)
QDateTime dt(const char* iso) {
    return QDateTime::fromString(QString::fromLatin1(iso),Qt::ISODate);
}
} // namespace

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().size()==3&&app.arguments().at(1)=="--sync-live"){
        using namespace okww::runtime::raid;
        const auto dir=app.arguments().at(2);
        int remain=3,passed=0;
        for(const auto game:{Challenge::Tower,Challenge::Sea,Challenge::Matrix}){
            auto *sync=CatalogSync::shared(game,dir);
            const QString mode=game==Challenge::Tower?"toa":game==Challenge::Sea?"whiwa":"dpmatrix";
            QObject::connect(sync,&CatalogSync::changed,sync,[&,sync,mode]{
                if(sync->busy()||sync->encounterRefreshPending()||sync->property("checked").toBool())return;
                sync->setProperty("checked",true);
                const auto data=intel::read(dir,mode);
                int gold=0,known=0,total=0;
                for(const auto &group:sync->catalog().protocols)for(const auto &card:group.cards)
                    if(!card.permanent&&card.quality==5)++gold;
                for(const auto &group:data.rows)for(const auto &e:group){++total;known+=e.known;}
                QTextStream(stdout)<<mode<<" cycle "<<sync->catalog().cycle<<" rows "<<data.rows.size()
                    <<" enemyStats "<<known<<"/"<<total<<" floorBuffRows "<<data.buffs.size()<<" gold "<<gold<<" "<<sync->message()<<Qt::endl;
                const auto &catalog=sync->catalog();
                const bool finished=mode=="toa"?(data.rows.size()==12&&!data.buffs.isEmpty()):
                    mode=="whiwa"?(data.rows.size()>=12&&gold>=1):
                                   (data.rows.size()>=4&&catalog.protocols.size()==2);
                if(finished&&known>0)++passed;
                if(--remain==0)QTimer::singleShot(400,&app,[&]{app.exit(passed==3?0:4);});
            });
            sync->refreshAtLaunch();sync->refreshAtLaunch();
        }
        QTimer::singleShot(170000,&app,[&]{app.exit(5);});
        return app.exec();
    }
    const auto now=dt("2026-12-13T16:37:00+08:00");
    {
        using namespace okww::runtime::raid;
        intel::Data encounter;
        encounter.cycle=7;encounter.checked=QDateTime::currentDateTimeUtc();
        encounter.expires=encounter.checked.addSecs(3600);
        const auto upper=intel::key(9,1),lower=intel::key(9,2);
        encounter.rows[upper]={{1,"known",{3},true},{2,"unknown",{},false}};
        encounter.rows[lower]={{3,"unknown",{},false}};
        CHECK(!encounter.confirmedHigh(upper));
        CHECK(encounter.fallbackHigh(upper).value_or(QSet<int>{}).contains(3));
        CHECK(!encounter.fallbackHigh(lower));
        CHECK(!encounter.fallbackHigh(intel::key(10,1)));
        encounter.expires=encounter.checked;
        CHECK(!encounter.fallbackHigh(upper));
    }
    {
        QTemporaryDir profile;
        CHECK(profile.isValid());
        QDir d(profile.path());
        CHECK(d.mkpath("cache/seasonal/encore-zh-Hans-Live-v1"));
        QFile sea(d.filePath("cache/seasonal/encore-zh-Hans-Live-v1/whiwa-retry-after-utc"));
        CHECK(sea.open(QIODevice::WriteOnly));
        sea.write(QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs).toUtf8());
        sea.close();
        CatalogSync ws(Challenge::Sea,profile.path());
        CatalogSync toa(Challenge::Tower,profile.path());
        CatalogSync matrix(Challenge::Matrix,profile.path());
        CHECK(!ws.message().isEmpty());
        CHECK(toa.message().isEmpty());
        CHECK(matrix.message().isEmpty());
    }
    Source network{now,true};
    Source cache{now,false};
    const QByteArray listing=R"([{"Season":0},{"Season":25,"current":false},{"Season":24,"Name":"test","current":true,"start":"2026-11-23","finish":"2026-12-21"}])";
    const QByteArray detail=R"({"season":24,"buffItems":[{"itemId":1,"orderIndex":8,"item":{"name":"Test A","qualityId":5,"icon":"https://other.invalid/x"}},{"itemId":2,"orderIndex":8,"item":{"name":"Test B","qualityId":4}}]})";
    const QByteArray example=R"({"Id":1,"Name":"Test A","QualityId":5,"TypeName":"信物","AttributesDescription":"效果<br>最多使用<span>2</span>次","ObtainedShowDescription":"A<br />B"})";
    auto a=parseWhiwa(listing,detail,{{1,example}},network,now);
    CHECK(a.state==State::NetworkReference);
    CHECK(a.cycle==24);
    CHECK(a.protocols.size()==1 && a.protocols[0].cards.size()==2);
    CHECK(a.protocols[0].cards[0].effect==QStringLiteral("A\nB"));
    CHECK(a.protocols[0].cards[0].describedMaxUses==2);
    const QByteArray fixed=R"({"season":0,"buffItems":[{"itemId":3,"item":{"name":"Base","qualityId":3}}]})";
    const QByteArray unlimited=R"({"Id":3,"Name":"Base","QualityId":3,"TypeName":"信物","AttributesDescription":"不限制使用次数"})";
    CHECK(whiwaHasBase(listing));
    auto all=parseWhiwa(listing,detail,{{3,unlimited}},network,now,fixed);
    CHECK(all.valid()&&all.protocols[0].cards.size()==3);
    CHECK(all.protocols[0].cards.last().key=="whiwa:0:3"&&all.protocols[0].cards.last().permanent);
    CHECK(all.protocols[0].cards.last().unlimited&&!all.protocols[0].cards[0].permanent);
    CHECK(!parseWhiwa(listing,detail,{},network,now,QByteArray(fixed).replace("season\":0","season\":4")).valid());
    CHECK(!parseWhiwa(listing,detail,{},network,now,QByteArray(fixed).replace("itemId\":3","itemId\":2")).valid());
    CHECK(a.protocols[0].cards[0].icon.isEmpty());
    CHECK(a.protocols[0].cards[1].effect.isEmpty());
    CHECK(a.protocols[0].cards[0].key!=a.protocols[0].cards[1].key);
    CHECK(classify(a,cache,now)==State::CachedReference);
    CHECK(classify(a,network,now.addSecs(6*3600+1))==State::CachedReference);
    CHECK(classify(a,network,now.addSecs(-301))==State::NeedsConfirmation);
    CHECK(classify(a,network,dt("2026-12-20T16:01:00Z"))==State::NeedsConfirmation);
    CHECK(classify(a,network,dt("2026-12-22T00:00:00+08:00"))==State::Expired);
    CHECK(!parseWhiwa(listing,QByteArray(detail).replace("24","25"),{},network,now).valid());
    CHECK(!parseWhiwa(listing,QByteArray(detail).replace("itemId\":2","itemId\":1"),{},network,now).valid());
    CHECK(!parseWhiwa(listing,QByteArray(2097153,' '),{},network,now).valid());
    CHECK(!parseWhiwa(listing,"{\"season\":24,\"buffItems\":[]}",{},network,now).valid());
    CHECK(!parseWhiwa(listing,"bad",{},network,now).valid());
    CHECK(whiwaCycle(QByteArray(listing).replace("false","true"))==0);
    CHECK(whiwaCycle(QByteArray(listing).replace("true","false"))==0);
    CHECK(whiwaCycle(QByteArray(listing).replace("25","24"))==0);
    CHECK(whiwaCycle(QByteArray(listing).replace("\"current\":true","\"current\":true,\"Current\":false"))==0);
    auto b=parseWhiwa(listing,QByteArray(detail).replace("buffItems","BuffItems"),{{2,example}},network,now);
    CHECK(b.valid() && b.protocols[0].cards[1].effect.isEmpty());
    CHECK(allowedIcon(QStringLiteral("https://api-v2.encore.moe/resource/Data/Game/Aki/UI/UIResources/Common/Image/IconMowing80/test.webp")));
    CHECK(!allowedIcon(QStringLiteral("https://api-v2.encore.moe/resource/Data/Game/Aki/UI/UIResources/Common/Image/IconMowing80/../test.webp")));
    CHECK(!allowedIcon(QStringLiteral("https://api-v2.encore.moe.evil.invalid/resource/Data/Game/Aki/UI/UIResources/Common/Image/IconMowing80/test.webp")));
    CHECK(!allowedIcon(QStringLiteral("http://api-v2.encore.moe/resource/Data/Game/Aki/UI/UIResources/Common/Image/IconMowing80/test.webp")));
    const QByteArray ml=R"([{"Season":9,"SeasonId":2,"Name":"s2p4","EndVersion":"3.8","LevelIds":[17]},{"Season":10,"SeasonId":3}])";
    const QByteArray md=R"({"Season":9,"SeasonId":2,"Name":"s2p4","EndVersion":"3.8","LevelIds":[17],"Levels":[{"Id":17,"Name":"protocol","NewTowerBuffCount":1,"NewTowerBuffs":[{"Id":42,"Name":"card","Desc":"ok<br>good"},{"Id":39,"Name":"card2","Desc":"good"}]}]})";
    const MatrixWindow window{9,2,QStringLiteral("3.8"),now.addSecs(-100),dt("2026-12-22T04:00:00+08:00")};
    const auto matrix=parseMatrix(ml,md,window,network,now);
    CHECK(matrix.state==State::NetworkReference);
    CHECK(matrix.protocols[0].cards[0].effect==QStringLiteral("ok\ngood"));
    CHECK(matrix.protocols[0].cards[1].key==QStringLiteral("dpmatrix:9:17:39"));
    CHECK(parseMatrix(ml,md,{},network,now).state==State::NeedsConfirmation);
    CHECK(parseMatrix(ml,md,window,cache,now).state==State::CachedReference);
    CHECK(parseMatrix(ml,md,window,network,window.validUntil).state==State::Expired);
    CHECK(parseMatrix(ml,md,window,network,window.validFrom.addSecs(-1)).state==State::NeedsConfirmation);
    CHECK(!parseMatrix(ml,QByteArray(md).replace("3.8","3.9"),window,network,now).valid());
    CHECK(!parseMatrix(ml,QByteArray(md).replace("39","42"),window,network,now).valid());
    CHECK(!parseMatrix(ml,QByteArray(md).replace("Count\":1","Count\":3"),window,network,now).valid());
    CHECK(!parseMatrix(ml,QByteArray(md).replace("[17]","[18]"),window,network,now).valid());
    CHECK(!parseMatrix(ml,QByteArray(md).replace("Id\":17","Id\":19"),window,network,now).valid());
    CHECK(matrixCycles(QByteArray(ml).replace("10","9")).isEmpty());
    if (app.arguments().size()==2) {
        const auto base=app.arguments().at(1)+QStringLiteral("/");
        QHash<int,QByteArray> details;
        for (int id=71500110;id<=71500113;++id)
            details.insert(id,read(base+QStringLiteral("item-%1.json").arg(id)));
        auto liveSea=parseWhiwa(read(base+QStringLiteral("whiwa.json")),read(base+QStringLiteral("whiwa-24.json")),details,cache,now);
        CHECK(liveSea.state==State::CachedReference);
        CHECK(liveSea.protocols[0].cards.size()==4);
        for (const auto& card:liveSea.protocols[0].cards) {
            CHECK(card.describedMaxUses==2 && card.hasEffect() && !card.icon.isEmpty());
        }
        const auto baseData=read(base+QStringLiteral("whiwa-0.json"));
        if(!baseData.isEmpty()){
            for(const auto &v:QJsonDocument::fromJson(baseData).object()["buffItems"].toArray()){
                const int id=v.toObject()["itemId"].toInt();
                details.insert(id,read(base+QStringLiteral("item-%1.json").arg(id)));
            }
            auto merged=parseWhiwa(read(base+QStringLiteral("whiwa.json")),read(base+QStringLiteral("whiwa-24.json")),details,cache,now,baseData);
            CHECK(merged.valid()&&merged.protocols[0].cards.size()==21);
            int permanent=0,limited=0,unlimitedCount=0;
            for(const auto &card:merged.protocols[0].cards){
                CHECK(card.hasEffect()&&!card.icon.isEmpty());
                permanent+=int(card.permanent);
                limited+=int(card.describedMaxUses==2);unlimitedCount+=int(card.unlimited);
            }
            CHECK(permanent==17&&limited==11&&unlimitedCount==10);
        }
        auto liveMatrix=parseMatrix(read(base+QStringLiteral("dpmatrix.json")),read(base+QStringLiteral("dpmatrix-9.json")),window,cache,now);
        CHECK(liveMatrix.state==State::CachedReference && liveMatrix.protocols.size()==2);
        for (const auto& proto:liveMatrix.protocols) {
            CHECK(proto.cards.size()==4 && proto.choiceCount==1);
            for (const auto& card:proto.cards) CHECK(!card.icon.isEmpty() && !card.name.isEmpty() && card.hasEffect());
        }
    }
    QTextStream(stdout)<<"PASS: "<<count<<" QtCore assertions ("<<qVersion()<<")\n";
    return 0;
}
