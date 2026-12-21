#pragma once
#include <QtCore>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QWidget>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace okww::art {
// Metadata and read-only image lookup only. This object never mutates the
// runtime combat registry, team profile, OCR files, or a user's game state.
struct Role {
    int id=0,quality=0;
    QString name,element,weapon,face,figure,faceHash,figureHash,source;
    qint64 checked=0;
};
struct Identity {
    int id=0;
    QString name;
    double score=0.,margin=0.;
};
struct Picture { int id;QString name;QImage pixels; };

class Archive final : public QObject {
    Q_OBJECT
  public:
    explicit Archive(QString directory,bool mayNetwork,QObject *parent=nullptr);
    static QString directory();
    static Archive *of(const QWidget *control);
    static bool isArtUrl(const QString &url,bool head);
    static bool isAllowedEndpoint(const QUrl &url);
    static QString normalizedName(QString name);
    static QString canonicalName(QString name);
    static QImage decode(const QByteArray &data,bool head);
    static QVector<Role> parseIndex(const QByteArray &bytes);
    static bool applyDetail(Role &role,const QByteArray &bytes);
    static Identity identify(const QVector<Picture>& gallery,const QImage& query);
    static QVector<Identity> identifyImage(const QVector<Picture>& gallery,const QImage& image);
    static bool isRover(int id);
    static int roverVariant(int id);
    static QString alternate(int id);
    static QString displayName(const Role &role);
    void registerLocal(const QJsonArray &catalog);
    QString engineId(int id) const;
    int idFor(const QString &nameOrId) const;
    bool searchMatch(const QString &id,const QString &query) const;
    QPixmap picture(int id,bool head=false,int limit=740);
    QPixmap figure(const QString &id,int limit=740){return picture(idFor(id),false,limit);}
    QVector<Picture> faces();
    QVector<int> ids() const;
    Role info(int id) const{return records_.value(id);}
    bool available(int id,bool head=false) const;
    int localTotal() const{return local_.size();}
    int localCount(bool head=false) const;
    QString status() const;
    bool busy() const{return busy_;}
    bool onlineAllowed() const{return networkAllowed_;}
    bool automatic() const{return automatic_;}
    void setAutomatic(bool enabled);
    void refresh(bool force=false);
    void cancel();
    void setRoverVariant(int id);
    qint64 lastCheck() const{return checked_;}
    void startTimer();
    QString cachePath() const{return path_;}
    QString issue() const{return error_;}
    bool load();
    // Invoked only by local verification tools; never writes to source files.
    bool verifyAll();
  signals:
    void changed();
    void completed();
  private:
    friend class ArchiveTests;
    QHash<int,Role> records_;
    QMap<QString,QString> local_;
    QHash<QString,int> known_;
    QString path_;
    QNetworkAccessManager *net_=nullptr;
    bool networkAllowed_=false,busy_=false,automatic_=true;
    int rover_=1502;
    qint64 checked_=0;
    QString error_;
    int inFlight_=0,total_=0,done_=0,errors_=0;
    struct Job{int kind=0;int id=0;QString url;int attempt=0;};
    QQueue<Job> jobs_;
    QList<QPointer<QNetworkReply>> active_;
    QCache<QString,QImage> images_{45000};
    std::unique_ptr<QLockFile> guard_;
    quint64 generation_=0;
    QHash<QString,QString> downloaded_;
    void queue(Job job);
    void pump();
    void request(Job job);
    void consume(Job job,const QByteArray &data,QString failure);
    void scheduleImages(int id);
    void finishJob(bool ok);
    void finishRun(QString issue={});
    void indexNames();
    QString blobPath(const QString &hash) const;
    bool validFile(const QString &hash) const;
    bool commit();
    bool storeImage(int id,bool head,const QString &url,const QByteArray &bytes);
    bool attach(int id,bool head,const QString &url,QString hash);
    bool acceptIndex(const QVector<Role> &roles);
    bool acceptDetail(int id,const QByteArray &bytes);
    bool lock();
    static QByteArray sha(const QByteArray &data);
    QImage readImage(const QString &hash,bool head,int maxSide);
};
void showArchive(QWidget *owner,Archive *archive,int initial=0,const QImage &frame={});
} // namespace okww::art
