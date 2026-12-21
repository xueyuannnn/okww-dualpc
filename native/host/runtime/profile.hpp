#pragma once
#include "common.hpp"
#include <QFileInfo>

namespace okww::runtime {
class Profile {
    QString directory_,catalogDirectory_;
    QJsonObject schema_;
    mutable std::recursive_mutex mutex_;
    QMap<QString, QJsonObject> values_;
    struct RustRequest {
        QString catalog, id, key;
        QJsonValue input, fallback;
        QJsonObject matrixEdit;
    };
    struct RustResult {
        QString path;
        QJsonObject object;
        QJsonValue value;
    };
    RustResult rustProfile(int method, RustRequest request);
    QJsonObject defaults(const QString &group) const;
    QString filename(const QString &group) const;

  public:
    class ThreadOverride {
        const Profile *previousProfile_ = nullptr;
        QString previousGroup_;
        QJsonObject previousValues_;
        bool active_ = true;
      public:
        ThreadOverride(const Profile &profile, QString group, QJsonObject values);
        ~ThreadOverride();
        ThreadOverride(const ThreadOverride &) = delete;
        ThreadOverride &operator=(const ThreadOverride &) = delete;
        void clear();
    };
    Profile(QString directory, const QString &catalog);
    QJsonObject group(const QString &id) const;
    // Resolve an inherited setting once for the complete active raid.
    QJsonObject raidConfig(const QString &id) const;
    QJsonValue value(const QString &id, const QString &key, QJsonValue fallback = {}) const;
    void set(const QString &id, const QString &key, const QJsonValue &value, const QJsonObject &matrixEdit = {});
    void reset(const QString &id);
    QJsonObject catalog() const;
    QString dataDirectory()const{return QFileInfo(directory_).absolutePath();}
    const QString &catalogDirectory()const{return catalogDirectory_;}
};
} // namespace okww::runtime
