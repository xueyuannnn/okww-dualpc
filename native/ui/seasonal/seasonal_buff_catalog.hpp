#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QUrl>

namespace okww::seasonal {

// Pure QtCore: no network, account, screen, input, or automatic selection.
// All labels/effects are plain text. Do not pass them to a rich-text renderer.
enum class State { Invalid, NetworkReference, CachedReference, NeedsConfirmation, Expired };
struct Source {
    QDateTime checkedAt;    // when this listing/detail pair was validated, NOT cache read time
    bool fromNetwork = false;
};
struct Card {
    int id = 0;            // seasonal itemId or NewTowerBuffs[].Id
    QString key;           // includes season/phase and, for matrix, protocol ID
    QString name;
    QString effect;        // empty = detail unavailable or unverified
    QUrl icon;             // empty = render local fallback icon
    int quality = 0;
    int describedMaxUses = 0; // 0 = unknown. Never remaining uses.
    bool permanent = false;  // sourced from /whiwa/0, not necessarily available on this account
    bool unlimited = false;  // explicit item description, never inferred from a missing cap
    bool hasEffect() const { return !effect.isEmpty(); }
};
struct Protocol {
    int id = 0;
    QString name;
    int choiceCount = 0;
    QList<Card> cards;
};
struct Catalog {
    State state = State::Invalid;
    QString error;
    QString mode;
    int cycle = 0;          // whiwa Season or matrix Season, NOT matrix SeasonId
    int seasonId = 0;       // matrix only
    QString label;
    QString version;
    QDate startsOn, finishesOn; // date-only values as listed; not reset timestamps
    QDateTime checkedAt, verifiedFrom, verifiedUntil;
    QList<Protocol> protocols; // whiwa uses one group (id 0), no inferred game ordinal
    bool valid() const { return state != State::Invalid; }
};
struct MatrixWindow {
    int phase = 0;         // endpoint ID: NOT SeasonId
    int seasonId = 0;      // top-level multi-phase season
    QString endVersion;
    QDateTime validFrom, validUntil; // independent evidence, half-open UTC-aware interval
};

// Listings are small. Never guess a phase via max(Season) or index-back.
int whiwaCycle(const QByteArray& listing);
bool whiwaHasBase(const QByteArray& listing);
QList<int> matrixCycles(const QByteArray& listing);
// Supply the inventory keyed by itemId; missing details do NOT block reference cards.
Catalog parseWhiwa(const QByteArray& listing, const QByteArray& details,
                   const QHash<int, QByteArray>& inventory, Source source, QDateTime now,
                   const QByteArray& permanent = {});
// A manual/unverified phase is browseable as NeedsConfirmation, never advertised as current.
Catalog parseMatrix(const QByteArray& listing, const QByteArray& details,
                    const MatrixWindow& window, Source source, QDateTime now);
// Re-evaluate on resume, network changes, refresh failure, or before presenting saved plans.
State classify(const Catalog& catalog, Source source, QDateTime now);
bool allowedIcon(const QString& url);

} // namespace okww::seasonal
