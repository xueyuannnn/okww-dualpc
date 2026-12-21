#pragma once
#include "seasonal_catalog_sync.hpp"
#include <QDialog>
#include <QJsonObject>

namespace okww::seasonal {

struct TeamScope {
    QString key;
    QString label;
};

// Pass the existing profile's seasonal-reference subobject. Replace ONLY that subobject
// with resultDraft() after Accepted. The dialog never writes a task, queue, ordinal, or
// battle setting. Matrix scope keys are supplied by the owning team editor.
class BuffPicker final : public QDialog {
  public:
    BuffPicker(Challenge game, const QString &profileDir, const QJsonObject &savedReferences,
               const QList<TeamScope> &teams = {}, const QString &initialTeam = {},
               QWidget *parent = nullptr, QNetworkAccessManager *testTransport = nullptr);
    ~BuffPicker() override;
    QJsonObject resultDraft() const;
    void preferProtocol(const QString &name);

  protected:
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;

  private:
    class Impl;
    std::unique_ptr<Impl> d;
};
} // namespace okww::seasonal
