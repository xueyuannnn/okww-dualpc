#include "../ui/role_archive.hpp"
#include <QtTest>
#include <QtNetwork>
#include <QApplication>

namespace okww::art {
class ArchiveTests final:public QObject {
    Q_OBJECT
    QString provider=qEnvironmentVariable("OKWW_ROLE_FIXTURE");
    QString home=qEnvironmentVariable("OKWW_ROLE_HOME");
    QByteArray readFile(const QString &name){
        QFile f(name);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    }
    QJsonArray local(){
        return QJsonDocument::fromJson(readFile(QString(OKWW_SOURCE_ROOT)+"/native/resources/catalog.json")).object()["characters"].toArray();
    }
  private slots:
    void domainsAndNames(){
        QVERIFY(Archive::isAllowedEndpoint(QUrl("https://api-v2.encore.moe/api/zh-Hans/character?v=Live")));
        QVERIFY(Archive::isAllowedEndpoint(QUrl("https://api.encore.moe/zh-Hans/character/1512?v=Live")));
        QVERIFY(!Archive::isAllowedEndpoint(QUrl("http://api-v2.encore.moe/api/zh-Hans/character?v=Live")));
        QVERIFY(!Archive::isAllowedEndpoint(QUrl("https://api-v2.encore.moe/api/zh-Hans/character?v=Beta")));
        QVERIFY(!Archive::isAllowedEndpoint(QUrl("https://api-v2.encore.moe.other.invalid/api/zh-Hans/character?v=Live")));
        QVERIFY(!Archive::isAllowedEndpoint(QUrl("https://alien@api-v2.encore.moe/api/zh-Hans/character?v=Live")));
        QVERIFY(!Archive::isAllowedEndpoint(QUrl("file:///C:/sample")));
        QVERIFY(!Archive::isAllowedEndpoint(QUrl("https://wiki.biligame.com/wutheringwaves/api.php?action=login")));
        QVERIFY(!Archive::isArtUrl("https://api-v2.encore.moe/resource/Data/Game/Aki/UI/UIResources/UiQuest/Image/ChuanShuo/T_IconChuanShuo1_UI.webp",false));
        QVERIFY(Archive::isArtUrl("https://patchwiki.biligame.com/images/wutheringwaves/6/66/auzfes1fi9msix3czmredibptuo0yhi.png",false));
        QCOMPARE(Archive::normalizedName("清霄"),QString("清宵"));QCOMPARE(Archive::normalizedName("锁瞑"),QString("锁暝"));
        QCOMPARE(Archive::roverVariant(1309),1501);QCOMPARE(Archive::roverVariant(1310),1502);
        QVERIFY(Archive::normalizedName("秧秧")!=Archive::normalizedName("秧秧·玄翎"));
        QVERIFY(Archive::decode("not an image",false).isNull());QVERIFY(Archive::parseIndex("{}").isEmpty());
    }


    void imageLookup(){
        if(home.isEmpty())QSKIP("Opt-in approved cache");
        Archive archive(home,false);archive.registerLocal(local());auto faces=archive.faces();QCOMPARE(faces.size(),59);
        int correct=0;for(const auto &p:faces){
            auto query=p.pixels.scaled(90,90,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
            auto found=Archive::identify(faces,query);if(found.id==p.id)++correct;
            else qInfo()<<"missed icon"<<p.id<<found.id<<found.score<<found.margin;
        }
        qInfo()<<"resized heads"<<correct<<"/"<<faces.size();QCOMPARE(correct,faces.size());
        QImage uniform(94,94,QImage::Format_RGB32);uniform.fill(QColor("#475764"));QCOMPARE(Archive::identify(faces,uniform).id,0);
        auto repeated=faces;repeated.push_back({3344,"other",faces.first().pixels});
        QCOMPARE(Archive::identify(repeated,faces.first().pixels).id,0);
        QImage blank(1920,1080,QImage::Format_RGB32);blank.fill(Qt::black);
        auto unknown=Archive::identifyImage(faces,blank);QCOMPARE(unknown.size(),3);for(const auto &x:unknown)QVERIFY(!x.id);
    }
    void annotatedSamples(){
        if(home.isEmpty()||provider.isEmpty())QSKIP("Opt-in private local annotations");
        Archive archive(home,false);auto faces=archive.faces();int hits=0,misses=0,wrong=0;QJsonArray trace;
        auto examples=QJsonDocument::fromJson(readFile(provider+"/annotations.json")).array();QVERIFY(examples.size()>=50);
        QString last;QImage frame;
        for(auto item:examples){
            auto row=item.toObject();auto b=row["bbox"].toArray();auto file=row["image"].toString();
            QVERIFY(QRegularExpression(R"(^(?:upstream-(?:20261121|characters)/)?images/[a-zA-Z0-9_-]{1,64}\.png$)").match(file).hasMatch());
            if(file!=last){last=file;frame=QImage(QString(OKWW_SOURCE_ROOT)+"/assets/"+file);}
            QVERIFY(!frame.isNull());const auto query=frame.copy(b.at(0).toInt(),b.at(1).toInt(),b.at(2).toInt(),b.at(3).toInt());
            auto found=Archive::identify(faces,query);
            if(found.id==row["id"].toInt())++hits;else if(found.id)++wrong;else ++misses;
            trace<<QJsonObject{{"key",row["key"]},{"truth",row["id"]},{"result",found.id},{"score",found.score},{"margin",found.margin}};
        }
        qInfo()<<"independent local crops"<<examples.size()<<"matched"<<hits<<"abstained"<<misses<<"wrong"<<wrong;
        QFile f(provider+"/recognition-results.json");QVERIFY(f.open(QIODevice::WriteOnly));f.write(QJsonDocument(trace).toJson());
        QCOMPARE(wrong,0);QVERIFY(hits>=30);
    }
    void incrementalNetwork(){
        if(qEnvironmentVariable("OKWW_ATLAS_TEST_PUBLIC")!="1"||home.isEmpty())QSKIP("Opt-in HTTP read only");
        QTemporaryDir tmp;QVERIFY(tmp.isValid());QDir().mkpath(tmp.path()+"/images");
        auto json=QJsonDocument::fromJson(readFile(home+"/index.json")).object();
        QJsonArray demo;
        for(auto v:json["entries"].toArray()){
            auto entry=v.toObject();const int id=entry["id"].toInt();
            if(id==1512||id==1306)continue;
            demo<<v;
            for(QString key:{"faceHash","figureHash"}){
                auto hash=entry.value(key).toString();QVERIFY(QRegularExpression("^[a-f0-9]{64}$").match(hash).hasMatch());
                auto file="/images/"+hash+".asset";if(!QFile::exists(tmp.path()+file))QVERIFY(QFile::copy(home+file,tmp.path()+file));
            }
        }
        json["entries"]=demo;json["checked"]=0;
        QFile file(tmp.path()+"/index.json");QVERIFY(file.open(QIODevice::WriteOnly));file.write(QJsonDocument(json).toJson());file.close();
        Archive archive(tmp.path(),true);archive.registerLocal(local());
        QCOMPARE(archive.localCount(),56);
        QSignalSpy completed(&archive,&Archive::completed);
        archive.refresh(true);QTRY_VERIFY_WITH_TIMEOUT(completed.count()>0,125000);
        qInfo()<<"Native sync"<<archive.ids().size()<<archive.localCount()<<archive.localCount(true)<<archive.status();
        qInfo()<<"Lily"<<archive.info(1512).figure<<"Augusta"<<archive.info(1306).figure;
        QVERIFY(archive.available(1512));QVERIFY(archive.available(1306));
        QVERIFY(archive.available(1512,true));QVERIFY(archive.available(1306,true));
        QVERIFY(!archive.figure("莉莉").isNull());QVERIFY(!archive.figure("奥古斯塔").isNull());
        Archive restored(tmp.path(),false);restored.registerLocal(local());QCOMPARE(restored.localCount(),58);
        archive.setAutomatic(false);archive.refresh(false);QVERIFY(!archive.busy());
        Archive off(tmp.path(),true);QVERIFY(!off.automatic());
        archive.refresh(true);archive.cancel();QVERIFY(!archive.busy());QCOMPARE(archive.localCount(),58);
        QCoreApplication::processEvents();
    }
    void verifiedCache(){
        if(home.isEmpty())QSKIP("Optional private art cache not supplied");
        Archive archive(home,false);archive.registerLocal(local());
        QCOMPARE(archive.localTotal(),58);QCOMPARE(archive.ids().size(),65);
        QCOMPARE(archive.idFor("Rover"),1502);QCOMPARE(archive.idFor("秧秧"),1402);
        QCOMPARE(archive.idFor("秧秧·玄翎"),1610);QCOMPARE(archive.idFor("Qingxiao"),1413);
        QCOMPARE(archive.idFor("Suoming"),1312);QCOMPARE(archive.idFor("Verina"),1503);
        QCOMPARE(archive.idFor("清宵"),archive.idFor("清霄"));QCOMPARE(archive.idFor("锁暝"),archive.idFor("锁瞑"));
        QCOMPARE(archive.localCount(),58);QCOMPARE(archive.localCount(true),58);
        auto faces=archive.faces();qInfo()<<"head count"<<faces.size();
        QStringList incomplete;
        for(const auto id:archive.ids()){
            const auto image=archive.picture(id);
            if(image.isNull()||archive.picture(id,true,256).isNull())incomplete<<QString::number(id);
        }
        QVERIFY2(incomplete.isEmpty(),qPrintable(incomplete.join(',')));QCOMPARE(faces.size(),59);
        for(auto i:local())QVERIFY2(!archive.figure(i.toObject()["id"].toString()).isNull(),qPrintable(i.toObject()["id"].toString()));
        auto before=archive.figure("Rover").toImage();archive.setRoverVariant(1501);
        QCOMPARE(archive.idFor("Rover"),1501);QVERIFY(archive.figure("Rover").toImage()!=before);
        QVERIFY(archive.figure("unlisted").isNull());
        archive.refresh(true);QVERIFY(!archive.busy());
    }
    void catalogTransition(){
        if(provider.isEmpty())QSKIP("Optional Live samples not supplied");
        const auto live=Archive::parseIndex(readFile(provider+"/live.json"));QCOMPARE(live.size(),65);
        QTemporaryDir tmp;QVERIFY(tmp.isValid());
        Archive archive(tmp.path(),false);archive.registerLocal(local());
        auto previous=live;previous.removeIf([](const auto &r){return r.id==1512||r.id==1312||r.id==1311||r.id==1413||r.id==1212;});
        QCOMPARE(previous.size(),60);QVERIFY(archive.acceptIndex(previous));
        const auto process=[&](int id){return archive.acceptDetail(id,readFile(provider+"/live-"+QString::number(id)+".json"));};
        for(auto &r:previous)QVERIFY2(process(r.id),qPrintable(QString::number(r.id)));
        archive.indexNames();QVERIFY(!archive.idFor("莉莉"));QCOMPARE(archive.ids().size(),60);
        QVERIFY(archive.acceptIndex(live));
        for(auto &r:live)QVERIFY2(process(r.id),qPrintable(QString::number(r.id)));
        archive.indexNames();QCOMPARE(archive.idFor("莉莉"),1512);QCOMPARE(archive.ids().size(),65);
        QVERIFY(archive.acceptIndex(previous));QCOMPARE(archive.idFor("莉莉"),1512);QCOMPARE(archive.ids().size(),65);
        QVERIFY(!archive.acceptIndex(live.mid(0,3)));QCOMPARE(archive.ids().size(),65);
        auto lily=archive.info(1512);
        auto sample=QJsonDocument::fromJson(readFile(provider+"/live-1512.json")).object();
        sample["IsTrial"]=true;QVERIFY(!Archive::applyDetail(lily,QJsonDocument(sample).toJson()));
        sample["IsTrial"]=false;sample["Id"]=1311;QVERIFY(!Archive::applyDetail(lily,QJsonDocument(sample).toJson()));
        auto novel=live;Role extra=lily;extra.id=9876;extra.name="离线样例";extra.checked=0;novel<<extra;
        QVERIFY(archive.acceptIndex(novel));QVERIFY(!archive.idFor(extra.name));
        sample["Id"]=extra.id;sample["Name"]=extra.name;
        QVERIFY(archive.acceptDetail(extra.id,QJsonDocument(sample).toJson()));archive.indexNames();
        QCOMPARE(archive.idFor(extra.name),extra.id);QVERIFY(archive.engineId(extra.id).isEmpty());
        QVERIFY(archive.figure(extra.name).isNull());
    }
};
} // namespace okww::art
QTEST_MAIN(okww::art::ArchiveTests)
#include "test_role_archive.moc"
