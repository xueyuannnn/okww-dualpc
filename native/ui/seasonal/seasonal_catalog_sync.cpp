#include "seasonal_catalog_sync.hpp"
#include "../../host/runtime/seasonal_intel.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQueue>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QTimeZone>
#include <algorithm>
#ifdef OKWW_SEASONAL_OPENCV
#include <QtEndian>
#include <opencv2/imgcodecs.hpp>
#endif

namespace okww::seasonal {
namespace {
using namespace Qt::Literals::StringLiterals;
namespace intel=okww::runtime::raid::intel;
struct TowerPhase {int id=0;QDate start,end;QString label;};
TowerPhase towerPhase(const QByteArray &list,QDateTime now){
    const auto rows=QJsonDocument::fromJson(list).object()["seasons"].toArray();
    if(rows.isEmpty()||rows.size()>256)return {};
    const auto local=now.toOffsetFromUtc(28800).date();
    TowerPhase found;
    for(const auto &v:rows){
        const auto o=v.toObject();
        const auto start=QDate::fromString(o["start"].toString(),Qt::ISODate);
        const auto end=QDate::fromString(o["finish"].toString(),Qt::ISODate);
        // The website's current flag can lag. Require a unique date match
        // away from reset boundaries, never use the largest numeric season.
        if(!start.isValid()||!end.isValid()||local<=start||local>=end||start.daysTo(end)>45||o["areas"].toInt()!=3)continue;
        if(found.id)return {};
        found={o["id"].toInt(),start,end,intel::clean(o["name"].toString())};
        if(found.id<1)return {};
    }
    return found;
}
intel::Data encounters(const Catalog &c,const QByteArray &detail,const QByteArray &base={}){
    intel::Data data;data.cycle=c.cycle;data.checked=c.checkedAt;data.start=c.startsOn;data.end=c.finishesOn;
    if(c.mode=="dpmatrix"){
        if(c.state!=State::NetworkReference)return {};
        data.expires=c.verifiedUntil;
        for(const auto &lv:QJsonDocument::fromJson(detail).object()["Levels"].toArray()){
            const auto level=lv.toObject();
            const auto name=level["Name"].toString();
            const int protocol=name=="稳态协议"?1:name=="奇点扩张"?2:0;
            if(!protocol)continue;
            for(const auto &w:level["Waves"].toArray()){
                const auto wave=w.toObject();const int n=wave["Round"].toInt();
                if(n>=1&&n<=24)intel::append(data.rows[intel::key(protocol,n)],intel::enemy(wave,true));
            }
        }
    }else if(c.mode=="whiwa"){
        for(const auto &raw:{base,detail}){
            for(const auto &v:QJsonDocument::fromJson(raw).object()["levels"].toArray()){
                const auto row=v.toObject();const auto subs=row["stages"].toArray();
                const int n=row["endLess"].toBool()?12:row["orderIndex"].toInt();
                // Legacy levels with the same ordinal never override a season
                // entry. The UI's first six rows are the permanent region.
                if(subs.size()!=2||n<1||n>12||(raw==base&&n>6))continue;
                for(int half=0;half<2;++half){
                    const auto stage=subs[half].toObject();
                    const auto key=intel::key(n,half+1);
                    for(const auto &m:stage["monsters"].toArray())intel::append(data.rows[key],intel::enemy(m.toObject()));
                    auto add=[&](QString text){
                        if(text.size()>1800)return;
                        text.remove(QRegularExpression("<[^<>]{1,256}>"));
                        text.replace("&nbsp;"," ").replace("&amp;","&").replace("&#37;","%");
                        text=intel::clean(text.simplified(),280);
                        if(text.isEmpty())return;
                        auto &out=data.buffs[key];
                        if(out.size()<24&&!out.contains(text))out<<text;
                    };
                    add(stage["dungeonDesc"].toString());
                    for(const auto &buff:stage["buffs"].toArray())add(buff.toObject()["desc"].toString());
                }
            }
        }
    }else if(c.mode=="toa"){
        const auto d=QJsonDocument::fromJson(detail).object()[QString::number(c.cycle)].toObject();
        for(int area=1;area<=3;++area){
            const auto group=d[QString::number(area)].toObject();
            for(int floor=1;floor<=4;++floor){
                const auto variants=group[QString::number(floor)].toObject();
                for(const auto &rows:variants)for(const auto &v:rows.toArray()){
                    const auto row=v.toObject();
                    if(row["season"].toInt()!=c.cycle||row["areaNum"].toInt()!=area||row["floor"].toInt()!=floor)continue;
                    const auto key=intel::key(area,floor);
                    for(const auto &m:row["monsters"].toArray())intel::append(data.rows[key],intel::enemy(m.toObject()));
                    for(const auto &item:row["buffs"].toArray()){
                        const auto b=item.toObject();
                        auto raw=b["desc"].toString();
                        if(raw.isEmpty()||raw.size()>1800)continue;
                        raw.remove(QRegularExpression("<[^<>]{1,256}>"));
                        raw.replace("&nbsp;"," ").replace("&amp;","&").replace("&#37;","%");
                        const auto desc=intel::clean(raw.simplified(),280);
                        auto &out=data.buffs[key];
                        if(!desc.isEmpty()&&out.size()<24&&!out.contains(desc))out<<desc;
                    }
                }
            }
        }
    }
    return data;
}

constexpr qsizetype listLimit = 256 * 1024, detailLimit = 2 * 1024 * 1024;
constexpr qsizetype itemLimit = 64 * 1024, imageLimit = 512 * 1024;
constexpr int cacheHours = 6;
constexpr int requestLimit = 2;
constexpr int optionalResources = 64; // bounded catalogue; do not truncate the base + rotation at 16

QDateTime refreshAfter(const Catalog &c) {
    auto due = c.checkedAt.addSecs(cacheHours * 3600);
    const auto checked = c.checkedAt.toOffsetFromUtc(8 * 3600);
    if (c.mode == u"dpmatrix" && c.verifiedUntil.isValid()) due = qMin(due, c.verifiedUntil);
    if (c.mode == u"whiwa" && c.finishesOn.isValid()) {
        // Day-only rollover: refresh near the boundary without inventing an exact reset hour.
        if (checked.date() == c.finishesOn) due = checked.addSecs(1800);
        else if (checked.date() < c.finishesOn)
            due = qMin(due, QDateTime(c.finishesOn, QTime(0,0), checked.timeZone()));
    }
    return due;
}

QByteArray readBounded(const QString &path, qsizetype limit) {
    if (path.isEmpty() || QFileInfo(path).isSymLink()) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit || file.size() < 1) return {};
    const auto bytes = file.read(limit + 1);
    return bytes.size() <= limit ? bytes : QByteArray();
}
bool save(const QString &path, const QByteArray &bytes) {
    if (path.isEmpty() || QFileInfo(path).isSymLink() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
}
QByteArray json(const QJsonObject &o) {
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}
QByteArray json(const QJsonArray &a) {
    return QJsonDocument(a).toJson(QJsonDocument::Compact);
}

QImage decode(const QByteArray &data) {
    if (data.size() < 16 || data.size() > imageLimit || !data.startsWith("RIFF") ||
        data.mid(8, 4) != "WEBP") return {};
#ifdef OKWW_SEASONAL_OPENCV
    // Bound the dimensions and reject animated WebP before allocating pixels.
    if (data.size() < 32) return {};
    const auto *p = reinterpret_cast<const uchar *>(data.constData());
    if (qFromLittleEndian<quint32>(p + 4) != quint32(data.size() - 8)) return {};
    const auto kind = data.mid(12, 4);
    int width = 0, height = 0;
    if (kind == "VP8X" && qFromLittleEndian<quint32>(p + 16) == 10 && !(p[20] & 2)) {
        width = 1 + int(qFromLittleEndian<quint32>(p + 24) & 0xffffff);
        height = 1 + int(qFromLittleEndian<quint32>(p + 27) & 0xffffff);
    } else if (kind == "VP8L" && p[20] == 0x2f) {
        const auto fields = qFromLittleEndian<quint32>(p + 21);
        width = 1 + int(fields & 0x3fff); height = 1 + int((fields >> 14) & 0x3fff);
    } else if (kind == "VP8 " && p[23] == 0x9d && p[24] == 1 && p[25] == 0x2a) {
        width = qFromLittleEndian<quint16>(p + 26) & 0x3fff;
        height = qFromLittleEndian<quint16>(p + 28) & 0x3fff;
    }
    if (width < 1 || height < 1 || width > 512 || height > 512) return {};
    try {
        cv::Mat buffer(1, int(data.size()), CV_8U, const_cast<char *>(data.constData()));
        const cv::Mat decoded = cv::imdecode(buffer, cv::IMREAD_UNCHANGED);
        if (decoded.cols != width || decoded.rows != height ||
            (decoded.type() != CV_8UC4 && decoded.type() != CV_8UC3)) return {};
        const auto fmt = decoded.type() == CV_8UC4 ? QImage::Format_ARGB32 : QImage::Format_BGR888;
        return QImage(decoded.data, width, height, qsizetype(decoded.step), fmt).copy();
    } catch (const cv::Exception &) { return {}; }
#else
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "webp");
    reader.setAutoDetectImageFormat(false);
    const QSize size = reader.size();
    if (!size.isValid() || size.isEmpty() || size.width() > 512 || size.height() > 512 ||
        reader.imageCount() > 1) return {};
    auto result = reader.read();
    return result.size() == size ? result : QImage();
#endif
}

// Cache only the fields needed by the existing defensive parser. Do not retain the
// enemy roster, encounter modifiers, wave records, or opaque third-party fields.
QJsonObject snapshot(const Catalog &c) {
    QJsonObject head{{"Season", c.cycle}, {"Name", c.label}};
    QJsonObject detail, items, permanent;
    if (c.mode == u"whiwa") {
        head["current"] = true;
        head["start"] = c.startsOn.toString(Qt::ISODate);
        head["finish"] = c.finishesOn.toString(Qt::ISODate);
        QJsonArray rows, fixed;
        for (const Card &b : c.protocols.front().cards) {
            const QJsonObject item{{"name", b.name}, {"qualityId", b.quality}, {"iconSmall", b.icon.toString()}};
            (b.permanent ? fixed : rows).append(QJsonObject{{"itemId", b.id}, {"item", item}});
            if (!b.effect.isEmpty()) {
                const QString cap = b.describedMaxUses > 0
                    ? u"最多使用%1次"_s.arg(b.describedMaxUses) : b.unlimited ? u"不限制使用次数"_s : QString();
                items[QString::number(b.id)] = QJsonObject{
                    {"Id", b.id}, {"QualityId", b.quality}, {"Name", b.name}, {"TypeName", u"信物"_s},
                    {"ObtainedShowDescription", b.effect}, {"AttributesDescription", cap}};
            }
        }
        detail = {{"season", c.cycle}, {"buffItems", rows}};
        if (!fixed.isEmpty()) permanent = {{"season", 0}, {"buffItems", fixed}};
    } else {
        head["SeasonId"] = c.seasonId;
        head["EndVersion"] = c.version;
        QJsonArray ids, levels;
        for (const Protocol &p : c.protocols) {
            ids.append(p.id);
            QJsonArray cards;
            for (const auto &b : p.cards)
                cards.append(QJsonObject{{"Id", b.id}, {"Name", b.name}, {"Desc", b.effect},
                                         {"Icon", b.icon.toString()}});
            levels.append(QJsonObject{{"Id", p.id}, {"Name", p.name}, {"NewTowerBuffCount", p.choiceCount},
                                      {"NewTowerBuffs", cards}});
        }
        head["LevelIds"] = ids;
        detail = head;
        detail["Levels"] = levels;
    }
    return {{"schema", 1}, {"mode", c.mode}, {"checked", c.checkedAt.toUTC().toString(Qt::ISODateWithMs)},
            {"entry", head}, {"detail", detail}, {"items", items}, {"base", permanent}};
}
Catalog restore(const QByteArray &bytes, const QString &mode, QDateTime now) {
    const auto saved = QJsonDocument::fromJson(bytes).object();
    if (saved["schema"].toInt() != 1 || saved["mode"].toString() != mode) return {};
    const auto stamp = saved["checked"].toString();
    const auto checked = QDateTime::fromString(stamp, Qt::ISODateWithMs);
    if (!stamp.endsWith(u'Z') || !checked.isValid() || checked > now.addSecs(300)) return {};
    const auto permanent = saved.value("base").toObject();
    QJsonArray listing{saved["entry"]};
    if (!permanent.isEmpty()) listing.append(QJsonObject{{"Season",0}});
    const auto list = json(listing);
    const auto detail = json(saved["detail"].toObject());
    if (mode == u"dpmatrix")
        return parseMatrix(list, detail, knownMatrixWindow(), {checked, false}, now);
    QHash<int, QByteArray> inventory;
    const auto items = saved["items"].toObject();
    if (items.size() > 64) return {};
    for (auto it = items.begin(); it != items.end(); ++it)
        inventory.insert(it.key().toInt(), json(it.value().toObject()));
    return parseWhiwa(list, detail, inventory, {checked, false}, now, permanent.isEmpty()?QByteArray{}:json(permanent));
}

QList<Phase> choices(const QByteArray &listing) {
    QList<Phase> result;
    const auto rows = QJsonDocument::fromJson(listing).array();
    const auto ids = matrixCycles(listing);
    if (ids.size() != rows.size()) return {};
    for (qsizetype i = 0; i < ids.size(); ++i) {
        const auto obj = rows.at(i).toObject();
        QString name = obj["Name"].toString(obj["name"].toString());
        if (name.isEmpty() || name.size() > 32 ||
            std::any_of(name.cbegin(), name.cend(), [](QChar ch) {
                return !ch.isPrint() || ch == u'<' || ch == u'>';
            })) name = u"阶段 %1"_s.arg(ids.at(i));
        result.append({ids.at(i), name});
    }
    return result;
}
} // namespace

MatrixWindow knownMatrixWindow() {
    // 3.8 S2-P4 confirmed community phase; CN end: https://mc.kurogames.com/main/news/detail/5779
    // https://wikiwiki.jp/w-w/終焉マトリクス gives Nov 19 at 05:00 JST (04:00 UTC+8).
    return {9, 2, u"3.8"_s, QDateTime::fromString(u"2026-11-19T04:00:00+08:00"_s, Qt::ISODate),
            QDateTime::fromString(u"2026-12-22T04:00:00+08:00"_s, Qt::ISODate)};
}
int currentPhase(const QList<int> &available, const MatrixWindow &window, QDateTime now) {
    if (!now.isValid() || !window.validFrom.isValid() || !window.validUntil.isValid() ||
        now < window.validFrom || now >= window.validUntil || !available.contains(window.phase)) return 0;
    return window.phase;
}

class CatalogSync::Impl final : public QObject {
  public:
    CatalogSync &owner;
    QString mode, folder, profileDir;
    QNetworkAccessManager *network;
    Catalog current;
    bool networkSource = false;
    QList<Phase> phases;
    QString message;
    QDateTime nextRefresh, blockedUntil;
    QHash<QUrl, QImage> photos;
    int phase = 0, requested = 0;
    bool fallback = false;
    QByteArray listing, detail, permanent;
    QHash<int, QByteArray> collected;
    int missing = 0;
    bool queuedEncounter=false;
    enum class Kind { Index, Detail, Base, Item, Image, Monster };
    intel::Data intelData;
    TowerPhase tower;
    int pendingMonsters=0;
    struct Job { Kind kind; QUrl url; qsizetype limit; int id; };
    QQueue<Job> jobs;
    QSet<QNetworkReply *> active;
    quint64 generation = 0;
    bool fetching = false;

    Impl(CatalogSync &parent, Challenge game, const QString &profile, QNetworkAccessManager *transport)
        : owner(parent), mode(game == Challenge::Sea ? u"whiwa"_s : game==Challenge::Tower ? u"toa"_s : u"dpmatrix"_s),
          profileDir(profile),network(transport) {
        if (!profile.isEmpty() && QDir::isAbsolutePath(profile))
            folder = QDir(profile).filePath(u"cache/seasonal/encore-zh-Hans-Live-v1/"_s);
        const auto now = QDateTime::currentDateTimeUtc();
        if (!folder.isEmpty()) {
            const auto blocked = QString::fromUtf8(readBounded(folder + mode + u"-retry-after-utc"_s, 64));
            const auto until = QDateTime::fromString(blocked, Qt::ISODateWithMs);
            if (until.isValid() && until > now && until <= now.addSecs(15*60+5)) {
                blockedUntil = until;
                message = u"请求受限，稍后再试"_s;
            }
        }
        intelData=intel::read(profileDir,mode);
        if(mode=="toa"&&intelData.active()){
            current.cycle=intelData.cycle;current.mode=mode;current.label=QString("第 %1 期").arg(intelData.cycle);
            current.checkedAt=intelData.checked;current.startsOn=intelData.start;current.finishesOn=intelData.end;
            current.state=State::CachedReference;
        }
        if(mode=="toa")return;
        const auto stored=readBounded(path(),detailLimit);
        current = restore(stored, mode, now);
        if (current.valid()) {
            if (mode == u"dpmatrix") phases.append({current.cycle, current.label});
            nextRefresh = refreshAfter(current);
            if(mode==u"whiwa"&&!QJsonDocument::fromJson(stored).object().contains("base")){
                // Rev9 saved only the four rotating entries. Upgrade on first open, not hours later.
                message = u"旧缓存仅含轮换信物，请更新常驻目录"_s;
                nextRefresh = {};
            }
            loadIcons(false);
        }
    }
    ~Impl() override { stop(); }
    QString path() const {
        return folder.isEmpty() ? QString() : folder + mode + u".json"_s;
    }
    QString iconPath(const QUrl &url) const {
        if (folder.isEmpty()) return {};
        const auto key = QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha256).toHex();
        return folder + u"icons/"_s + QString::fromLatin1(key) + u".webp"_s;
    }
    void stop() {
        ++generation;
        fetching = false;
        pendingMonsters=0;
        jobs.clear();
        const auto previous = active;
        active.clear();
        for (auto *r : previous) {
            r->disconnect(this);
            r->abort();
            r->deleteLater();
        }
    }
    void notify() {
        QMetaObject::invokeMethod(this, [this] { emit owner.changed(); }, Qt::QueuedConnection);
    }
    void checkAge() {
        if(mode=="toa")return;
        const auto state = classify(current, {current.checkedAt, networkSource}, QDateTime::currentDateTimeUtc());
        if (state != current.state) { current.state = state; notify(); }
    }
    void enqueue(Kind kind, const QString &route, qsizetype limit, int id = 0) {
        const QString base = fallback ? u"https://api.encore.moe/zh-Hans/"_s
                                      : u"https://api-v2.encore.moe/api/zh-Hans/"_s;
        jobs.enqueue({kind, QUrl(base + route + u"?v=Live"_s), limit, id});
    }
    void start(int choice, bool secondary = false) {
        stop();
        const auto now = QDateTime::currentDateTimeUtc();
        if (CatalogSync::offlineOnly()) { message = u"离线验收，仅使用本地缓存"_s; notify(); return; }
        if (blockedUntil > now) { message = u"请求受限，稍后再试"_s; notify(); return; }
        if (choice && (mode != u"dpmatrix" || !std::any_of(phases.cbegin(), phases.cend(),
            [choice](const Phase &p) { return p.id == choice; }))) {
            message = u"请先更新阶段列表"_s;
            notify();
            return;
        }
        requested = choice;
        fallback = secondary;
        phase = 0;
        permanent.clear();
        listing.clear();
        detail.clear();
        collected.clear();
        missing = 0;pendingMonsters=0;queuedEncounter=false;
        fetching = true;
        message = u"正在校验当期资料…"_s;
        enqueue(Kind::Index, mode, listLimit);
        notify();
        pump();
    }
    void fail(const QString &reason) {
        stop();
        message = reason;
        networkSource = false;
        nextRefresh = QDateTime::currentDateTimeUtc().addSecs(15 * 60);
        checkAge();
        notify();
    }
    void pump() {
        if (CatalogSync::offlineOnly()) { fail(u"离线验收，仅使用本地缓存"_s); return; }
        if (!network) network = new QNetworkAccessManager(this);
        while (!jobs.isEmpty() && active.size() < requestLimit) {
            const Job job = jobs.dequeue();
            QNetworkRequest req(job.url);
            req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
            req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
            req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
            req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
            req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
            req.setRawHeader("Accept", job.kind == Kind::Image ? "image/webp" : "application/json");
            req.setRawHeader("Accept-Encoding", "identity");
            req.setTransferTimeout(15000);
            auto *reply = network->get(req);
            active.insert(reply);
            reply->setReadBufferSize(job.limit + 1);
            const auto epoch = generation;
            auto body = std::make_shared<QByteArray>();
            QTimer::singleShot(25000, reply, [reply] {
                if (reply->isRunning()) { reply->setProperty("timedOut", true); reply->abort(); }
            });
            const auto drain = [reply, body, limit = job.limit] {
                if (reply->isOpen() && reply->bytesAvailable() > 0 && body->size() <= limit)
                    *body += reply->read(limit + 1 - body->size());
            };
            connect(reply, &QIODevice::readyRead, this, [reply, body, drain, limit = job.limit] {
                drain();
                if (body->size() > limit) reply->abort();
            });
            connect(reply, &QNetworkReply::finished, this, [this, reply, job, body, drain, epoch] {
                reply->deleteLater();
                if (epoch != generation || !active.remove(reply)) return;
                drain();
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const auto error = reply->error();
                const auto encoding = reply->rawHeader("Content-Encoding").trimmed().toLower();
                const bool ok = status == 200 && error == QNetworkReply::NoError && !body->isEmpty() &&
                    body->size() <= job.limit && reply->url() == job.url &&
                    (encoding.isEmpty() || encoding == "identity");
                if (status == 403 || status == 401 || status == 429) {
                    blockedUntil = QDateTime::currentDateTimeUtc().addSecs(15 * 60);
                    if (!folder.isEmpty())
                        save(folder + mode + u"-retry-after-utc"_s, blockedUntil.toString(Qt::ISODateWithMs).toUtf8());
                    if (job.kind == Kind::Image||job.kind==Kind::Monster) { 
                        if(pendingMonsters)saveIntel();
                        message=u"资料源暂时限流，保留已更新的本期内容"_s;
                        stop();notify();return;
                    }
                    fail(u"数据源暂时限制访问"_s);
                    return;
                }
                if (!ok && (job.kind == Kind::Index || job.kind == Kind::Detail || job.kind == Kind::Base)) {
                    const bool temporary = status >= 500 || error == QNetworkReply::TimeoutError ||
                        error == QNetworkReply::RemoteHostClosedError ||
                        error == QNetworkReply::TemporaryNetworkFailureError ||
                        error == QNetworkReply::ConnectionRefusedError ||
                        error == QNetworkReply::SslHandshakeFailedError || reply->property("timedOut").toBool();
                    if (!fallback && (temporary||status==404)) start(requested, true);
                    else fail(u"同步失败，保留原配置（%1 · HTTP %2 / Qt %3）"_s
                        .arg(job.url.path()).arg(status).arg(int(error)));
                    return;
                }
                accept(job, ok ? *body : QByteArray());
                if (epoch == generation) pump();
            });
        }
    }
    void saveIntel(){
        if(intelData.active()&&!intelData.rows.isEmpty())
            save(intel::path(profileDir,mode),intel::encode(intelData));
    }
    void queueIntel(const Catalog &c){
        auto next=encounters(c,detail,permanent);
        if(!next.active()||next.rows.isEmpty())return;
        // Fill from the previous same-cycle snapshot before scheduling
        // missing stats. Navigation never waits for these secondary requests.
        if(intelData.cycle==next.cycle)for(auto &list:next.rows)for(auto &e:list)
            if(!e.known)for(const auto &past:intelData.rows)for(const auto &prior:past)
                if(prior.known&&prior.id==e.id&&prior.name==e.name){e=prior;break;}
        intelData=std::move(next);saveIntel();
        const auto ids=intel::lookup(intelData);
        pendingMonsters=ids.size();
        for(int id:ids)enqueue(Kind::Monster,u"monster/"_s+QString::number(id),detailLimit,id);
    }
    void accept(const Job &job, const QByteArray &body) {
        if(job.kind==Kind::Monster){
            intel::enrich(intelData,job.id,QJsonDocument::fromJson(body).object());
            if(--pendingMonsters<=0){saveIntel();notify();}
            return;
        }
        if (job.kind == Kind::Image) {
            const auto image = decode(body);
            if (!image.isNull()) {
                photos.insert(job.url, image);
                save(iconPath(job.url), body);
                QMetaObject::invokeMethod(this, [this] { emit owner.iconsChanged(); }, Qt::QueuedConnection);
            }
            return;
        }
        const auto now = QDateTime::currentDateTimeUtc();
        if (job.kind == Kind::Index) {
            listing = body;
            if(mode==u"toa"){
                tower=towerPhase(listing,now);phase=tower.id;
                if(!phase){fail(u"深塔期次未能确认，保留原资料"_s);return;}
            }else if (mode == u"whiwa") {
                phase = whiwaCycle(listing);
                if (!phase) { fail(u"当前期次不明确"_s); return; }
                if (current.valid() && current.cycle > phase) { fail(u"资料期次回退，未替换缓存"_s); return; }
            } else {
                const auto available = matrixCycles(listing);
                if (available.isEmpty()) { fail(u"阶段列表无效"_s); return; }
                phases = choices(listing);
                phase = requested ? requested : currentPhase(available, knownMatrixWindow(), now);
                if (!phase || !available.contains(phase)) {
                    fail(u"请对照游戏选择阶段"_s);
                    return;
                }
            }
            enqueue(Kind::Detail, mode + u'/' + QString::number(phase), detailLimit);
            return;
        }
        if(mode==u"toa"&&job.kind==Kind::Detail){
            detail=body;
            Catalog next;
            next.mode=mode;next.cycle=tower.id;next.label=tower.label;
            next.startsOn=tower.start;next.finishesOn=tower.end;next.checkedAt=now;
            next.state=State::NetworkReference;
            auto resolved=encounters(next,detail);
            if(resolved.rows.size()!=12||!resolved.active()){
                fail(u"深塔楼层资料不完整，保留缓存"_s);return;
            }
            current=next;fetching=false;message.clear();
            queueIntel(next);
            detail.clear();listing.clear();notify();return;
        }
        if (job.kind == Kind::Item) {
            if (!body.isEmpty()) collected.insert(job.id, body);
            if (--missing > 0) return;
        } else {
            if (job.kind==Kind::Base) permanent=body;
            else detail = body;
            if (mode == u"whiwa") {
                if(job.kind==Kind::Detail && whiwaHasBase(listing)){
                    enqueue(Kind::Base,u"whiwa/0"_s,detailLimit);
                    return;
                }
                const auto first = parseWhiwa(listing, detail, {}, {now, true}, now, permanent);
                if (!first.valid()) { fail(u"信物数据校验失败"_s); return; }
                for (const auto &b : first.protocols.front().cards) {
                    if (missing >= optionalResources) break;
                    enqueue(Kind::Item, u"item/"_s + QString::number(b.id), itemLimit, b.id);
                    ++missing;
                }
                // Floor/half information is an independent validated refresh.
                // Do not wait for item descriptions or icon downloads to expose it.
                queueIntel(first);queuedEncounter=true;
                if(missing>0&&(!current.valid()||current.cycle!=first.cycle)){
                    current=first;networkSource=true;
                    // Valid current references can be displayed immediately;
                    // an absent description is left unverified until it arrives.
                    save(path(),json(snapshot(current)));
                    notify();
                }
                if (missing > 0) return;
            }
        }
        auto next = mode == u"whiwa" ? parseWhiwa(listing, detail, collected, {now, true}, now, permanent)
                                      : parseMatrix(listing, detail, knownMatrixWindow(), {now, true}, now);
        if (!next.valid() || next.cycle != phase || next.state == State::Expired ||
            (mode == u"whiwa" && (!next.startsOn.isValid() || !next.finishesOn.isValid() ||
             next.startsOn >= next.finishesOn || next.startsOn > now.toOffsetFromUtc(28800).date()))) {
            fail(u"期次或内容不符，未替换缓存"_s);
            return;
        }
        if (mode == u"whiwa") {
            for (const auto &b : next.protocols.front().cards) {
                if (b.hasEffect()) continue;
                // A transient item failure must not destroy a more complete saved generation.
                if (current.cycle == next.cycle && current.valid()) {
                    for (const auto &old : current.protocols.front().cards) {
                        if (old.key == b.key && old.hasEffect()) {
                            fail(u"部分效果未返回，保留原缓存"_s);
                            return;
                        }
                    }
                }
                message = u"部分效果待核对"_s;
            }
        }
        current = std::move(next);
        fetching = false;
        if(message.startsWith(u"正在校验"_s))message.clear();
        networkSource = true;
        nextRefresh = refreshAfter(current);
        if (!save(path(), json(snapshot(current)))) message = u"缓存未写入，仅本次可用"_s;
        if(!queuedEncounter)queueIntel(current);
        collected.clear();
        listing.clear();
        detail.clear();
        permanent.clear();
        loadIcons(true);
        notify();
    }
    void loadIcons(bool online) {
        photos.clear();
#ifndef OKWW_SEASONAL_OPENCV
        if (!QImageReader::supportedImageFormats().contains("webp")) return;
#endif
        QSet<QUrl> seen;
        for (const auto &group : current.protocols) {
            for (const auto &b : group.cards) {
                if (seen.size() >= optionalResources) return;
                if (!allowedIcon(b.icon.toString()) || seen.contains(b.icon)) continue;
                seen.insert(b.icon);
                const QString file = iconPath(b.icon);
                const auto local = decode(readBounded(file, imageLimit));
                if (!local.isNull()) photos.insert(b.icon, local);
                if (online && (local.isNull() ||
                    QFileInfo(file).lastModified().addDays(7) <= QDateTime::currentDateTimeUtc()))
                    jobs.enqueue({Kind::Image, b.icon, imageLimit, 0});
            }
        }
    }
};

CatalogSync::CatalogSync(Challenge game, const QString &profileDir, QObject *parent, QNetworkAccessManager *test)
    : QObject(parent), d(std::make_unique<Impl>(*this, game, profileDir, test)) {}
CatalogSync::~CatalogSync() = default;
const Catalog &CatalogSync::catalog() const { return d->current; }
QList<Phase> CatalogSync::phases() const { return d->phases; }
QImage CatalogSync::icon(const Card &card) const { return d->photos.value(card.icon); }
QString CatalogSync::message() const { return d->message; }
bool CatalogSync::busy() const { return d->fetching; }
bool CatalogSync::encounterRefreshPending() const { return d->pendingMonsters>0; }
bool CatalogSync::offlineOnly() {
    const auto *app = QCoreApplication::instance();
    return app && app->property("offlineReview").toBool();
}
void CatalogSync::checkAge() { d->checkAge(); }
void CatalogSync::syncIfDue() {
    d->checkAge();
    if (offlineOnly()) return;
    const auto now = QDateTime::currentDateTimeUtc();
    if (!d->fetching && d->nextRefresh <= now && d->blockedUntil <= now) d->start(0);
}
CatalogSync *CatalogSync::shared(Challenge game, const QString &profileDir) {
    auto *app=QCoreApplication::instance();
    const auto id=u"okww-seasonal:%1:%2"_s.arg(int(game)).arg(QDir::cleanPath(profileDir));
    if(auto *existing=app->findChild<CatalogSync *>(id,Qt::FindDirectChildrenOnly))return existing;
    auto *sync=new CatalogSync(game,profileDir,app);
    sync->setObjectName(id);
    return sync;
}
void CatalogSync::refreshAtLaunch() {
    if(property("launchChecked").toBool())return;
    setProperty("launchChecked",true);
    refresh();
}
void CatalogSync::refresh(int choice) {
    if(!d->fetching&&!d->pendingMonsters)d->start(choice);
}
void CatalogSync::cancel() { d->stop(); d->notify(); }
} // namespace okww::seasonal
