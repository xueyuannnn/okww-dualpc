#pragma once

#include "seasonal_buff_catalog.hpp"
#include <QImage>
#include <QObject>
#include <memory>

class QNetworkAccessManager;

namespace okww::seasonal {

enum class Challenge { Sea, Matrix, Tower };

struct Phase {
    int id;
    QString label;
};

// Date-constrained evidence, not a periodic prediction. Unknown phases remain browse-only
// until a player explicitly verifies them in the UI.
MatrixWindow knownMatrixWindow();
int currentPhase(const QList<int> &available, const MatrixWindow &window, QDateTime now);

// A single owner per visible pane; never run from the capture or input loop.
// The optional test transport must outlive this object. No automatic requests in ctor.
class CatalogSync final : public QObject {
    Q_OBJECT
  public:
    explicit CatalogSync(Challenge game, const QString &profileDir,
                         QObject *parent = nullptr, QNetworkAccessManager *testTransport = nullptr);
    ~CatalogSync() override;
    const Catalog &catalog() const;
    QList<Phase> phases() const;
    QImage icon(const Card &card) const;
    QString message() const;
    bool busy() const;
    bool encounterRefreshPending() const;
    static bool offlineOnly();
    static CatalogSync *shared(Challenge game, const QString &profileDir);
    void refreshAtLaunch();
    void checkAge();
    void syncIfDue();
    void refresh(int requestedPhase = 0);
    void cancel();

  signals:
    void changed();
    void iconsChanged();

  private:
    class Impl;
    std::unique_ptr<Impl> d;
};
} // namespace okww::seasonal
