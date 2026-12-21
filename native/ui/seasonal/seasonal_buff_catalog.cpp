#include "seasonal_buff_catalog.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <limits>

namespace okww::seasonal {
namespace {
constexpr qsizetype listLimit = 256 * 1024;
constexpr qsizetype detailLimit = 2 * 1024 * 1024;
constexpr qsizetype itemLimit = 64 * 1024;
constexpr qint64 networkWindow = 6 * 3600;
constexpr qint64 clockSkew = 300;

Catalog fail(const char* why) {
    Catalog result;
    result.error = QString::fromLatin1(why);
    return result;
}
QJsonDocument document(const QByteArray& b, qsizetype limit) {
    if (b.isEmpty() || b.size() > limit) return {};
    return QJsonDocument::fromJson(b);
}
// OpenAPI examples and actual Live responses differ in first-letter case.
QJsonValue field(const QJsonObject& o, const char* key) {
    auto name = QString::fromLatin1(key);
    auto a = o.value(name);
    name[0] = name[0].isLower() ? name[0].toUpper() : name[0].toLower();
    const auto b = o.value(name);
    if (!a.isUndefined() && !b.isUndefined() && a != b) return QJsonValue(QJsonValue::Undefined);
    return a.isUndefined() ? b : a;
}
int number(const QJsonValue& v) {
    const int n = v.toInt(-1);
    return n > 0 ? n : 0;
}
QString plain(const QJsonValue& v, qsizetype maxLen = 96) {
    if (!v.isString()) return {};
    QString s = v.toString();
    if (s.size() > maxLen * 6) return {};
    static const QRegularExpression br(QStringLiteral("<br\\s*/?>"),QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression markup(QStringLiteral("<[^<>]*>"));
    static const QRegularExpression controls(QStringLiteral("[\\x00-\\x09\\x0b-\\x1f\\x7f\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}]"));
    s.replace(br,QStringLiteral("\n"));
    s.remove(markup);
    s.remove(controls);
    s.replace(QStringLiteral("&nbsp;"),QStringLiteral(" "));
    s.replace(QStringLiteral("&amp;"),QStringLiteral("&"));
    s = s.trimmed();
    if (s.size() > maxLen || s.contains(QLatin1Char('<')) || s.contains(QLatin1Char('>'))) return {};
    return s;
}
QUrl icon(const QJsonValue& v) {
    const QString s = v.toString();
    return allowedIcon(s) ? QUrl(s,QUrl::StrictMode) : QUrl();
}
QJsonObject seaRow(const QByteArray& b) {
    const auto a = document(b,listLimit).array();
    if (a.isEmpty() || a.size()>512) return {};
    QJsonObject selected;
    QSet<int> seen;
    for (const auto& val : a) {
        const auto o = val.toObject();
        const auto i = field(o,"Season").toInt(-1);
        if (i<0 || seen.contains(i)) return {};
        seen.insert(i);
        if (i==0) continue; // separate permanent catalog
        const auto active = field(o,"current");
        if (!active.isBool()) return {};
        if (!active.toBool()) continue;
        if (!selected.isEmpty()) return {};
        selected = o;
    }
    return selected;
}
void itemEffect(Card& card, const QByteArray& item) {
    const auto obj=document(item,itemLimit).object();
    if (number(field(obj,"Id"))!=card.id || plain(field(obj,"Name"))!=card.name ||
        number(field(obj,"QualityId"))!=card.quality ||
        plain(field(obj,"TypeName"))!=QStringLiteral("信物")) return;
    const auto longText=plain(field(obj,"AttributesDescription"),1536);
    card.effect=plain(field(obj,"ObtainedShowDescription"),1024);
    if (card.effect.isEmpty()) card.effect=longText;
    static const QRegularExpression cap(QStringLiteral("最多使用\\s*([0-9]{1,2})\\s*次"));
    const auto match=cap.match(longText);
    if (match.hasMatch()) card.describedMaxUses=match.captured(1).toInt();
    else card.unlimited=longText.contains(QStringLiteral("不限制使用次数"));
}
} // namespace

bool allowedIcon(const QString& url) {
    if (url.size()>512) return false;
    static const QRegularExpression pattern(QStringLiteral(
        "\\Ahttps://api-v2\\.encore\\.moe/resource/Data/Game/Aki/UI/UIResources/Common/Image/"
        "(?:IconAttribute|IconMowing(?:80|160)?)/[A-Za-z0-9_]+\\.webp\\z"));
    return pattern.match(url).hasMatch();
}
int whiwaCycle(const QByteArray& listing) {
    return number(field(seaRow(listing),"Season"));
}
bool whiwaHasBase(const QByteArray& listing) {
    if (!whiwaCycle(listing)) return false;
    for (const auto &v:document(listing,listLimit).array())
        if (field(v.toObject(),"Season").toInt(-1)==0) return true;
    return false;
}
QList<int> matrixCycles(const QByteArray& listing) {
    QList<int> cycles;
    const auto a=document(listing,listLimit).array();
    if (a.isEmpty() || a.size()>512) return {};
    for (const auto& v:a) {
        const auto i=number(field(v.toObject(),"Season"));
        if (!i || cycles.contains(i)) return {};
        cycles.append(i);
    }
    return cycles;
}
State classify(const Catalog& catalog, Source source, QDateTime now) {
    if (!catalog.cycle || !catalog.error.isEmpty() || catalog.protocols.isEmpty() || !now.isValid())
        return State::Invalid;
    if (catalog.mode==QStringLiteral("whiwa")) {
        const auto cn=now.toOffsetFromUtc(8*3600).date();
        if (!catalog.startsOn.isValid() || !catalog.finishesOn.isValid() ||
            catalog.startsOn>=catalog.finishesOn) return State::NeedsConfirmation;
        if (cn>catalog.finishesOn) return State::Expired;
        // Date-only provider data: neither side of the exact reset is confirmed.
        if (cn<=catalog.startsOn || cn==catalog.finishesOn) return State::NeedsConfirmation;
    } else if (catalog.mode==QStringLiteral("dpmatrix")) {
        if (!catalog.verifiedFrom.isValid() || !catalog.verifiedUntil.isValid() ||
            catalog.verifiedFrom>=catalog.verifiedUntil) return State::NeedsConfirmation;
        if (now>=catalog.verifiedUntil) return State::Expired;
        if (now<catalog.verifiedFrom) return State::NeedsConfirmation;
    } else return State::Invalid;
    if (!source.checkedAt.isValid() || source.checkedAt!=catalog.checkedAt ||
        source.checkedAt.secsTo(now)<-clockSkew) return State::NeedsConfirmation;
    if (!source.fromNetwork || source.checkedAt.secsTo(now)>networkWindow)
        return State::CachedReference;
    return State::NetworkReference;
}
Catalog parseWhiwa(const QByteArray& listing,const QByteArray& details,
                   const QHash<int,QByteArray>& inventory,Source source,QDateTime now,
                   const QByteArray& permanent) {
    const auto current=seaRow(listing);
    const auto d=document(details,detailLimit).object();
    const int cycle=number(field(current,"Season"));
    if (!cycle || cycle!=number(field(d,"season"))) return fail("whiwa_cycle_mismatch");
    Catalog c;
    c.mode=QStringLiteral("whiwa");
    c.cycle=cycle;
    c.label=plain(field(current,"Name"));
    c.startsOn=QDate::fromString(field(current,"start").toString(),Qt::ISODate);
    c.finishesOn=QDate::fromString(field(current,"finish").toString(),Qt::ISODate);
    c.checkedAt=source.checkedAt;
    auto list=field(d,"buffItems").toArray();
    const int rotatingCount=int(list.size());
    if (!rotatingCount) return fail("whiwa_empty_rotation");
    if (!permanent.isEmpty()) {
        const auto fixed=document(permanent,detailLimit).object();
        const auto rows=field(fixed,"buffItems").toArray();
        if (!whiwaHasBase(listing) || field(fixed,"season").toInt(-1)!=0 || rows.isEmpty() ||
            rows.size()+list.size()>64) return fail("whiwa_base_mismatch");
        for (const auto &v:rows) list.append(v);
    }
    if (list.isEmpty() || list.size()>64) return fail("whiwa_empty_or_oversize");
    QSet<int> ids;
    Protocol group;
    group.name=permanent.isEmpty()?QStringLiteral("当期轮换信物"):QStringLiteral("当期与常驻信物");
    int rowNumber=0;
    for (const auto& value:list) {
        const auto row=value.toObject(), item=field(row,"item").toObject();
        Card card;
        card.id=number(field(row,"itemId"));
        card.quality=number(field(item,"qualityId"));
        card.name=plain(field(item,"name"));
        if (!card.id || ids.contains(card.id) || !card.quality || card.quality>9 || card.name.isEmpty())
            return fail("whiwa_bad_or_duplicate_item");
        ids.insert(card.id);
        card.permanent=rowNumber++>=rotatingCount;
        card.key=QStringLiteral("whiwa:%1:%2").arg(card.permanent?0:cycle).arg(card.id);
        card.icon=icon(field(item,"iconSmall"));
        if (card.icon.isEmpty()) card.icon=icon(field(item,"icon"));
        auto it=inventory.constFind(card.id);
        if (it!=inventory.constEnd()) itemEffect(card,it.value());
        group.cards.append(card);
    }
    c.protocols.append(group);
    c.state=classify(c,source,now);
    return c;
}
Catalog parseMatrix(const QByteArray& listing,const QByteArray& details,
                    const MatrixWindow& window,Source source,QDateTime now) {
    const auto d=document(details,detailLimit).object();
    const auto cycle=number(field(d,"Season"));
    if (!cycle || !matrixCycles(listing).contains(cycle)) return fail("matrix_unknown_or_duplicate_phase");
    QJsonObject entry;
    for (const auto& v:document(listing,listLimit).array()) {
        const QJsonObject o=v.toObject();
        if (number(field(o,"Season"))==cycle) {entry=o;break;}
    }
    Catalog c;
    c.mode=QStringLiteral("dpmatrix");
    c.cycle=cycle;
    c.seasonId=field(d,"SeasonId").toInt(-1);
    c.label=plain(field(d,"Name"));
    c.version=plain(field(d,"EndVersion"),24);
    c.checkedAt=source.checkedAt;
    if (c.seasonId<0 || c.seasonId!=field(entry,"SeasonId").toInt(-1) ||
        c.version!=plain(field(entry,"EndVersion"),24) ||
        c.label.isEmpty() || c.label!=plain(field(entry,"Name")))
        return fail("matrix_phase_metadata_mismatch");
    if (window.phase==cycle && window.seasonId==c.seasonId &&
        !c.version.isEmpty() && window.endVersion==c.version) {
        c.verifiedFrom=window.validFrom;
        c.verifiedUntil=window.validUntil;
    }
    const auto levelIds=field(entry,"LevelIds").toArray();
    const auto levels=field(d,"Levels").toArray();
    if (levelIds!=field(d,"LevelIds").toArray() || levelIds.isEmpty() ||
        levelIds.size()>8 || levelIds.size()!=levels.size()) return fail("matrix_protocol_set_mismatch");
    QSet<int> ids;
    for (const auto& v:levels) {
        const auto lv=v.toObject();
        Protocol p;
        p.id=number(field(lv,"Id"));
        p.name=plain(field(lv,"Name"));
        p.choiceCount=number(field(lv,"NewTowerBuffCount"));
        const auto cards=field(lv,"NewTowerBuffs").toArray();
        if (!p.id || ids.contains(p.id) || !levelIds.contains(p.id) || p.name.isEmpty() ||
            cards.size()>32 || p.choiceCount<1 || p.choiceCount>cards.size()) return fail("matrix_bad_protocol");
        ids.insert(p.id);
        QSet<int> buffIds;
        for (const auto& b:cards) {
            auto o=b.toObject();
            Card card;
            card.id=number(field(o,"Id"));
            card.name=plain(field(o,"Name"));
            card.effect=plain(field(o,"Desc"),1536);
            card.icon=icon(field(o,"Icon"));
            if (!card.id || buffIds.contains(card.id) || card.name.isEmpty() || card.effect.isEmpty())
                return fail("matrix_bad_or_duplicate_buff");
            buffIds.insert(card.id);
            card.key=QStringLiteral("dpmatrix:%1:%2:%3").arg(cycle).arg(p.id).arg(card.id);
            p.cards.append(card);
        }
        c.protocols.append(p);
    }
    c.state=classify(c,source,now);
    return c;
}
} // namespace okww::seasonal
