#include "role_archive.hpp"
#include <QtNetwork>
#include <QtEndian>
#include <QtConcurrent/QtConcurrentRun>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>

namespace okww::art {
namespace {
const QString indexUrl="https://api-v2.encore.moe/api/zh-Hans/character";
const QString live="?v=Live";
const QString legacy="https://api.encore.moe/zh-Hans/character";
const QString assets="https://api-v2.encore.moe/resource/Data/Game/Aki/UI/UIResources/Common/Image/";
constexpr int limitJson=5*1024*1024,limitArt=6*1024*1024;
const QRegularExpression digest("^[0-9a-f]{64}$");
const QRegularExpression namePattern(QStringLiteral(R"(^[\p{L}\p{N}·・.'’ _：:\-]{1,48}$)"));
bool validName(const QString &s){return s==s.trimmed()&&namePattern.match(s).hasMatch();}
bool validId(int i){return i>=1000&&i<100000;}
qint64 now(){return QDateTime::currentSecsSinceEpoch();}
QByteArray limitedRead(const QString &path,qint64 max){
    const QFileInfo info(path);if(!info.isFile()||info.isSymLink()||info.size()<=0||info.size()>max)return {};
    QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};auto bytes=f.read(max+1);
    return bytes.size()>max?QByteArray{}:bytes;
}
bool save(const QString &path,const QByteArray &bytes){
    if(bytes.isEmpty()||QFileInfo(path).isSymLink())return false;
    QSaveFile f(path);return f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size()&&f.commit();
}
QString unwrap(QJsonValue val){return val.isObject()?val.toObject()["Content"].toString():val.toString();}
bool basic(const Role &r){
    return validId(r.id)&&validName(r.name)&&validName(r.element)&&validName(r.weapon)
        &&r.quality>=1&&r.quality<=6&&Archive::isArtUrl(r.face,true);
}
QString key(const QString &s){return s.normalized(QString::NormalizationForm_KC).trimmed().toCaseFolded();}
}
QString Archive::directory(){
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("OKWW/CharacterAtlas/v1");
}
Archive *Archive::of(const QWidget *control){
    for(auto w=control;w;w=w->parentWidget())
        if(auto o=w->property("okww.characterArchive").value<QObject*>())return qobject_cast<Archive*>(o);
    return nullptr;
}
QString Archive::normalizedName(QString name){
    name=key(name);name.replace(QChar(0x30fb),QChar(0xb7));
    if(name=="清霄")return "清宵";
    if(name=="锁瞑")return "锁暝";
    return name;
}
QString Archive::canonicalName(QString name){
    return normalizedName(name);
}
bool Archive::isRover(int id){
    switch(id){case 1501:case 1502:case 1604:case 1605:case 1406:case 1408:case 1309:case 1310:return true;default:return false;}
}
int Archive::roverVariant(int id){
    if(!isRover(id))return 0;
    return id==1501||id==1605||id==1406||id==1309?1501:1502;
}
QString Archive::displayName(const Role &r){
    if(!isRover(r.id))return r.name;
    return r.name+(roverVariant(r.id)==1501?" · 男":" · 女");
}
static QString wikiQuery(const QString &name);
QString Archive::alternate(int){return {};}
bool Archive::isArtUrl(const QString &url,bool head){
    static const QRegularExpression wiki(R"(^https://patchwiki\.biligame\.com/images/wutheringwaves/[a-fA-F0-9]/[a-fA-F0-9]{2}/[a-zA-Z0-9_-]{10,80}\.png$)");
    if(!head&&wiki.match(url).hasMatch())return true;
    const auto prefix=assets+(head?"IconRoleHead256/":"PixActivity/");
    if(!url.startsWith(prefix)||url.size()>245)return false;
    static const QRegularExpression fileName(R"(^[a-zA-Z0-9_-]{3,110}\.webp$)");
    return fileName.match(url.mid(prefix.size())).hasMatch();
}
bool Archive::isAllowedEndpoint(const QUrl &u){
    if(!u.isValid()||u.scheme()!="https"||!u.userInfo().isEmpty()||u.port()!=-1||u.hasFragment())return false;
    const auto str=u.toString(QUrl::FullyEncoded);
    if(isArtUrl(str,false)||isArtUrl(str,true))return true;
    if(u.host()=="wiki.biligame.com"){
        const auto title=QUrlQuery(u).queryItemValue("titles",QUrl::FullyDecoded);
        if(!title.startsWith("File:角色 ")||!title.endsWith(" 立绘.png"))return false;
        return str==wikiQuery(title.mid(8,title.size()-15));
    }
    static const QRegularExpression api(R"(^https://(?:api-v2\.encore\.moe/api|api\.encore\.moe)/zh-Hans/character(?:/[1-9][0-9]{3,4})?\?v=Live$)");
    return api.match(str).hasMatch();
}
QVector<Role> Archive::parseIndex(const QByteArray &raw){
    QVector<Role> result;
    if(raw.isEmpty()||raw.size()>limitJson)return result;
    auto list=QJsonDocument::fromJson(raw).object()["roleList"].toArray();
    if(list.size()>512)return {};
    QSet<int> unique;
    for(auto v:list){
        const auto j=v.toObject();Role r;
        r.id=j["Id"].toInt();r.name=unwrap(j["Name"]);r.quality=j["QualityId"].toInt();
        r.element=unwrap(j["Element"].toObject()["Name"]);r.weapon=unwrap(j["WeaponType"].toObject()["Name"]);
        r.face=j["RoleHeadIcon"].toString();
        if(!basic(r)||j["IsTrial"].toBool()||j["RoleType"].toInt(1)!=1)continue;
        if(unique.contains(r.id))return {};
        unique.insert(r.id);result.push_back(r);
    }
    return result;
}
bool Archive::applyDetail(Role &r,const QByteArray &raw){
    if(raw.size()>limitJson||raw.isEmpty()||!basic(r))return false;
    const auto j=QJsonDocument::fromJson(raw).object();
    if(j["Id"].toInt()!=r.id||unwrap(j["Name"])!=r.name||j["RoleType"].toInt()!=1||!j["IsTrial"].isBool()||
       j["IsTrial"].toBool(true)||j["RoleHeadIconLarge"].toString()!=r.face)return false;
    const auto candidate=j["RolePortrait"].toString();
    if(candidate.startsWith(assets)&&isArtUrl(candidate,false)){
        if(r.figureHash.isEmpty())r.figure=candidate;
    }
    else if(!r.figureHash.isEmpty())return false;
    // Some Rover variants point at a generic quest marker. Use the verified
    // body for that same sex, never a generic icon or a mismatched face.
    r.checked=now();r.source=indexUrl+"/"+QString::number(r.id)+live;
    return true;
}
QByteArray Archive::sha(const QByteArray &data){return QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex();}
static quint32 little(const uchar *p,int n){quint32 r=0;while(n>0)r=(r<<8)+p[--n];return r;}
QImage Archive::decode(const QByteArray &bytes,bool head){
    if(bytes.size()<32||bytes.size()>limitArt)return {};
    int w=0,h=0;
    auto p=reinterpret_cast<const uchar *>(bytes.constData());
    if(bytes.startsWith("RIFF")&&bytes.mid(8,4)=="WEBP"&&little(p+4,4)+8==bytes.size()){
        if(bytes.mid(12,4)=="VP8X"){
            if((p[20]&2)!=0)return {}; // animations are not accepted
            w=1+int(little(p+24,3));h=1+int(little(p+27,3));
        }else if(bytes.mid(12,4)=="VP8L"&&p[20]==0x2f){
            const auto fields=little(p+21,4);w=1+(fields&0x3fff);h=1+((fields>>14)&0x3fff);
        }
    }else if(bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))&&bytes.mid(12,4)=="IHDR"){
        w=int(qFromBigEndian<quint32>(p+16));h=int(qFromBigEndian<quint32>(p+20));
    }
    if(w<=0||h<=0||w>4096||h>4096||qint64(w)*h>10000000)return {};
    if(head?(w<96||h<96||w>768||h>768||w!=h):(w<290||h<500))return {};
    try{
        const cv::Mat buf(1,int(bytes.size()),CV_8U,const_cast<char*>(bytes.constData()));
        cv::Mat decoded=cv::imdecode(buf,cv::IMREAD_UNCHANGED);
        if(decoded.rows!=h||decoded.cols!=w||decoded.type()!=CV_8UC4)return {};
        QImage image(decoded.data,w,h,qsizetype(decoded.step),QImage::Format_ARGB32);
        int x1=w,y1=h,x2=-1,y2=-1,visible=0;
        for(int y=0;y<h;y++){
            const auto line=reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for(int x=0;x<w;x++)if(qAlpha(line[x])>2){
                x1=std::min(x1,x);x2=std::max(x2,x);y1=std::min(y1,y);y2=std::max(y2,y);++visible;
            }
        }
        if(visible<w*h/80||visible>=w*h*.98)return {};
        if(head)return image.copy();
        const int cw=x2-x1+1,ch=y2-y1+1;
        if(cw<175||ch<480||double(cw)/ch>1.8||ch*1.9<h)return {};
        return image.copy(QRect(x1-2,y1-2,cw+4,ch+4).intersected(image.rect()));
    }catch(const cv::Exception&){return {};}
}
static QString wikiQuery(const QString &name){
    if(!validName(name))return {};
    QUrl url("https://wiki.biligame.com/wutheringwaves/api.php");QUrlQuery q;
    q.addQueryItem("action","query");q.addQueryItem("format","json");q.addQueryItem("formatversion","2");
    q.addQueryItem("prop","imageinfo");q.addQueryItem("iiprop","url|size");
    q.addQueryItem("titles","File:角色 "+name+" 立绘.png");
    url.setQuery(q);return url.toString(QUrl::FullyEncoded);
}
static QString wikiImage(const QString &name,const QByteArray &data){
    auto pages=QJsonDocument::fromJson(data).object()["query"].toObject()["pages"].toArray();
    if(pages.size()!=1)return {};
    auto row=pages.first().toObject();
    if(row["ns"].toInt()!=6||row["missing"].toBool()||row["invalid"].toBool())return {};
    auto title=row["title"].toString().replace('_',' ');
    if(title.section(':',1)!="角色 "+name+" 立绘.png")return {};
    auto info=row["imageinfo"].toArray();if(info.isEmpty())return {};
    auto value=info.first().toObject();const auto url=value["url"].toString();
    if(!url.startsWith("https://patchwiki.biligame.com/")||!Archive::isArtUrl(url,false))return {};
    return url;
}
Archive::Archive(QString directory,bool mayNetwork,QObject *parent)
    :QObject(parent),path_(std::move(directory)),networkAllowed_(mayNetwork&&!path_.isEmpty()){
    if(path_.isEmpty())return;
    if(auto prefs=QJsonDocument::fromJson(limitedRead(path_+"/options.json",4096)).object();!prefs.isEmpty()){
        automatic_=prefs.value("auto").toBool(true);
        if(prefs["rover"].toInt()==1501)rover_=1501;
    }
    load();
}
QString Archive::blobPath(const QString &h) const{
    return digest.match(h).hasMatch()?path_+"/images/"+h+".asset":QString{};
}
bool Archive::validFile(const QString &hash) const{
    if(hash.isEmpty())return false;
    QFileInfo fi(blobPath(hash));
    return fi.isFile()&&!fi.isSymLink()&&fi.size()>32&&fi.size()<=limitArt;
}
bool Archive::available(int id,bool head) const {
    if(!head&&isRover(id))id=roverVariant(id);
    auto i=records_.constFind(id);
    return i!=records_.cend()&&i->checked>0&&validFile(head?i->faceHash:i->figureHash);
}
bool Archive::load(){
    if(path_.isEmpty())return false;
    const auto json=QJsonDocument::fromJson(limitedRead(path_+"/index.json",limitJson)).object();
    if(json["schema"].toInt()!=1||json["source"]!=indexUrl+live)return false;
    const auto arr=json["entries"].toArray();if(arr.isEmpty()||arr.size()>512)return false;
    QHash<int,Role> staged;QHash<QString,int> owners;
    for(const auto &v:arr){
        auto row=v.toObject();Role r;
        r.id=row["id"].toInt();r.name=row["name"].toString();r.element=row["element"].toString();r.weapon=row["weapon"].toString();
        r.quality=row["quality"].toInt();r.figure=row["figure"].toString();r.face=row["face"].toString();
        r.faceHash=row["faceHash"].toString();r.figureHash=row["figureHash"].toString();
        r.checked=row["checked"].toInteger();r.source=row["source"].toString();
        if(!basic(r)||r.checked<=0||r.checked>now()+3600||staged.contains(r.id)||
           r.source!=indexUrl+"/"+QString::number(r.id)+live)continue;
        if(!validFile(r.faceHash))r.faceHash.clear();
        if(!isArtUrl(r.figure,false)){r.figure.clear();r.figureHash.clear();}
        if(!validFile(r.figureHash))r.figureHash.clear();
        for(auto token:{&r.faceHash,&r.figureHash}){
            if(token->isEmpty())continue;
            const auto first=owners.value(*token);
            if(first&&(!isRover(first)||roverVariant(first)!=roverVariant(r.id))){token->clear();continue;}
            owners.insert(*token,r.id);
        }
        staged.insert(r.id,r);
    }
    if(staged.isEmpty())return false;
    records_=std::move(staged);
    checked_=json["checked"].toInteger();if(checked_<0||checked_>now()+3600)checked_=0;
    indexNames();
    return true;
}
bool Archive::commit(){
    if(!networkAllowed_||!guard_||!guard_->isLocked())return false;
    QJsonArray entries;for(int id:ids()){
        auto r=records_.value(id);if(r.checked<=0)continue;
        entries.append(QJsonObject{{"id",id},{"name",r.name},{"element",r.element},{"weapon",r.weapon},{"quality",r.quality},
             {"face",r.face},{"figure",r.figure},{"faceHash",r.faceHash},{"figureHash",r.figureHash},
             {"source",r.source},{"checked",r.checked}});
    }
    if(entries.isEmpty())return false;
    QJsonObject doc{{"schema",1},{"source",indexUrl+live},{"checked",checked_},{"entries",entries},
       {"credit","Wuthering Waves / Kuro Games. Live data and images: Encore; supplemental illustrations: BWIKI. Private display cache; no redistribution."}};
    return save(path_+"/index.json",QJsonDocument(doc).toJson(QJsonDocument::Compact));
}
bool Archive::lock(){
    if(!networkAllowed_||!QDir().mkpath(path_+"/images")||QFileInfo(path_).isSymLink()||QFileInfo(path_+"/images").isSymLink())return false;
    guard_=std::make_unique<QLockFile>(path_+"/updating.lock");
    guard_->setStaleLockTime(0);return guard_->tryLock(0);
}
QVector<int> Archive::ids() const{
    QVector<int> result;
    for(const auto &r:records_)if(r.checked>0)result.push_back(r.id);
    std::sort(result.begin(),result.end());return result;
}
void Archive::registerLocal(const QJsonArray &catalog){
    QMap<QString,QString> local;
    for(auto j:catalog){
        const auto c=j.toObject();if(!c["id"].toString().isEmpty()&&!c["name"].toString().isEmpty())local[c["id"].toString()]=c["name"].toString();
    }
    if(!local.isEmpty()&&local!=local_){local_=local;indexNames();}
}
void Archive::indexNames(){
    known_.clear();
    auto put=[this](QString name,int id){
        const auto tag=normalizedName(name);if(tag.isEmpty())return;
        if(known_.contains(tag)&&known_.value(tag)!=id)known_[tag]=0;else known_[tag]=id;
    };
    for(const auto &r:records_)if(r.checked>0){
        put(displayName(r),r.id);if(!isRover(r.id))put(r.name,r.id);
    }
    if(records_.contains(rover_))put("漂泊者",rover_);
    for(auto i=local_.cbegin();i!=local_.cend();++i){
        const int id=known_.value(normalizedName(i.value()));if(id>0)put(i.key(),id);
    }
}
int Archive::idFor(const QString &name) const{return known_.value(normalizedName(name));}
QString Archive::engineId(int id) const{
    for(auto i=local_.cbegin();i!=local_.cend();++i){
        if(isRover(id)&&i.key()=="Rover")return i.key();
        if(id>0&&idFor(i.key())==id)return i.key();
    }
    return {};
}
bool Archive::searchMatch(const QString &id,const QString &query) const{
    const auto role=idFor(id);
    return role>0&&(records_.value(role).name.contains(normalizedName(query),Qt::CaseInsensitive)||QString::number(role)==query.trimmed());
}
int Archive::localCount(bool head) const{
    int count=0;for(auto i=local_.cbegin();i!=local_.cend();++i)count+=available(idFor(i.key()),head);return count;
}
QImage Archive::readImage(const QString &hash,bool head,int maxSide){
    if(!digest.match(hash).hasMatch())return {};
    const auto k=hash+":"+QString::number(maxSide)+(head?":h":":b");
    if(auto old=images_.object(k))return *old;
    const auto bytes=limitedRead(blobPath(hash),limitArt);
    if(bytes.isEmpty()||sha(bytes)!=hash.toLatin1())return {};
    auto image=decode(bytes,head);if(image.isNull())return {};
    if(std::max(image.width(),image.height())>maxSide)image=image.scaled(maxSide,maxSide,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    images_.insert(k,new QImage(image),int(image.sizeInBytes()/1024)+1);return image;
}
QPixmap Archive::picture(int id,bool head,int limit){
    if(!head&&isRover(id))id=roverVariant(id);
    const auto r=records_.value(id);if(!r.checked)return {};
    return QPixmap::fromImage(readImage(head?r.faceHash:r.figureHash,head,std::clamp(limit,48,1800)));
}
QVector<Picture> Archive::faces(){
    QVector<Picture> out;
    for(auto id:ids()){
        const auto r=records_.value(id);if(isRover(id)&&roverVariant(id)!=id)continue;
        const auto img=readImage(r.faceHash,true,256);if(img.isNull())continue;
        out.push_back({id,isRover(id)?QString("漂泊者 · ")+(roverVariant(id)==1502?"女":"男"):r.name,img});
    }
    return out;
}
bool Archive::verifyAll(){
    bool ok=!records_.isEmpty();
    for(int id:ids()){
        const auto r=records_.value(id);if(readImage(r.faceHash,true,256).isNull()||readImage(records_.value(isRover(id)?roverVariant(id):id).figureHash,false,740).isNull())ok=false;
    }
    return ok;
}
bool Archive::attach(int id,bool head,const QString &url,QString hash){
    auto it=records_.find(id);
    if(it==records_.end()||it->checked<=0||!isArtUrl(url,head)||!validFile(hash))return false;
    for(const auto &r:records_)if(id!=r.id&&(hash==r.faceHash||hash==r.figureHash)&&
            (!isRover(id)||roverVariant(id)!=roverVariant(r.id)))return false;
    if(head){if(it->face!=url||it->figureHash==hash)return false;it->faceHash=hash;}
    else{if(it->faceHash==hash)return false;it->figure=url;it->figureHash=hash;}
    downloaded_[url]=hash;return true;
}
bool Archive::storeImage(int id,bool head,const QString &url,const QByteArray &bytes){
    if(!networkAllowed_||!guard_||!guard_->isLocked()||!records_.contains(id)||!isArtUrl(url,head))return false;
    const auto image=decode(bytes,head);if(image.isNull())return false;
    const auto hash=QString::fromLatin1(sha(bytes));
    const auto path=blobPath(hash);
    if(sha(limitedRead(path,limitArt))!=hash.toLatin1()&&!save(path,bytes))return false;
    return attach(id,head,url,hash);
}
bool Archive::acceptIndex(const QVector<Role> &list){
    // A transient empty/partial result must not erase a working offline cache.
    if(list.size()<30||list.size()*2<records_.size())return false;
    int added=0;
    for(auto role:list){
        if(!basic(role))continue;
        if(auto i=records_.constFind(role.id);i!=records_.cend()&&i->checked>0){
            if(i->name!=role.name||i->face!=role.face)continue; // never reassign an existing ID
            role=*i;
        }
        records_[role.id]=role;++added;
    }
    return added>=30;
}
bool Archive::acceptDetail(int id,const QByteArray &bytes){
    auto it=records_.find(id);if(it==records_.end())return false;
    return applyDetail(*it,bytes);
}
QString Archive::status() const{
    QString text=QString("全身立绘 %1/%2   ·   头像索引 %3/%2").arg(localCount()).arg(localTotal()).arg(localCount(true));
    if(busy_)return text+QString("   ·   同步 %1/%2").arg(done_).arg(total_);
    if(!error_.isEmpty())return text+"   ·   "+error_;
    return text;
}
void Archive::setRoverVariant(int id){
    if(id!=1501&&id!=1502)return;
    rover_=id;indexNames();
    if(networkAllowed_&&QDir().mkpath(path_))
        save(path_+"/options.json",QJsonDocument(QJsonObject{{"auto",automatic_},{"rover",rover_}}).toJson());
    emit changed();
}
void Archive::setAutomatic(bool value){
    if(!networkAllowed_)return;
    if(!value&&busy_)cancel();
    automatic_=value;
    if(!QDir().mkpath(path_)||!save(path_+"/options.json",
       QJsonDocument(QJsonObject{{"auto",automatic_},{"rover",rover_}}).toJson()))error_="自更新偏好未保存";
    emit changed();
    if(value)refresh(false);
}
void Archive::startTimer(){
    if(!networkAllowed_)return;
    auto timer=new QTimer(this);timer->setInterval(60*60*1000);
    connect(timer,&QTimer::timeout,this,[this]{refresh(false);});timer->start();
    QTimer::singleShot(3500,this,[this]{refresh(false);});
}
void Archive::refresh(bool force){
    if(busy_||!networkAllowed_||(!force&&!automatic_))return;
    const auto due=checked_+(localCount()<localTotal()||localCount(true)<localTotal()?3600:86400);
    if(!force&&now()<due)return;
    if(!lock()){error_="缓存正被占用或不可写";emit changed();return;}
    // Another app instance may have completed a refresh since we opened.
    load();
    if(!force&&checked_>0&&now()<checked_+3600){guard_.reset();emit changed();return;}
    if(!net_)net_=new QNetworkAccessManager(this);
    ++generation_;inFlight_=total_=done_=errors_=0;error_.clear();downloaded_.clear();busy_=true;
    queue({0,0,indexUrl+live});emit changed();pump();
}
void Archive::cancel(){
    ++generation_;jobs_.clear();
    const auto replies=active_;active_.clear();for(auto reply:replies)if(reply)reply->abort();
    if(!busy_)return;
    guard_.reset();inFlight_=0;busy_=false;error_="同步已停止";emit changed();emit completed();
}
void Archive::queue(Job job){
    ++total_;jobs_.enqueue(std::move(job));
}
void Archive::scheduleImages(int id){
    const auto row=records_.value(id);if(!row.checked)return;
    for(bool face:{true,false}){
        if(!face&&isRover(id)&&roverVariant(id)!=id)continue;
        const auto url=face?row.face:row.figure;
        const auto hash=face?row.faceHash:row.figureHash;
        if(validFile(hash)&&sha(limitedRead(blobPath(hash),limitArt))==hash.toLatin1()){
            downloaded_[url]=hash;continue;
        }
        if(url.isEmpty()){
            if(!face&&!isRover(id))queue({4,id,wikiQuery(row.name)});
            continue;
        }
        if(attach(id,face,url,downloaded_.value(url)))continue;
        queue({face?3:2,id,url});
    }
}
void Archive::pump(){
    if(!busy_)return;
    while(inFlight_<2&&!jobs_.isEmpty()){
        auto j=jobs_.dequeue();++inFlight_;
        if((j.kind==2||j.kind==3)&&attach(j.id,j.kind==3,j.url,downloaded_.value(j.url))){
            ++done_;--inFlight_;continue;
        }
        request(std::move(j));
    }
    if(inFlight_==0&&jobs_.isEmpty())finishRun();
}
void Archive::request(Job job){
    const QUrl url(job.url,QUrl::StrictMode);
    const auto pass=generation_;
    if(!isAllowedEndpoint(url)){
        QTimer::singleShot(0,this,[=,this]{if(pass==generation_)consume(job,{},"来源不在允许列表");});return;
    }
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    req.setRawHeader("User-Agent","OKWW/0.2 (local character gallery; Windows)");
    req.setTransferTimeout(26000);
    auto reply=net_->get(req);active_<<reply;
    const int length=(job.kind==2||job.kind==3)?limitArt:limitJson;
    reply->setReadBufferSize(length+1);
    auto bytes=std::make_shared<QByteArray>();
    connect(reply,&QIODevice::readyRead,reply,[reply,length,bytes]{
        bytes->append(reply->read(length+1-bytes->size()));
        if(bytes->size()>length)reply->abort();
    });
    QTimer::singleShot(45000,reply,[reply]{if(reply->isRunning())reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[=,this]{
        active_.removeAll(reply);
        reply->deleteLater();
        if(pass!=generation_||!busy_)return;
        if(reply->isOpen()&&bytes->size()<=length)bytes->append(reply->read(length+1-bytes->size()));
        const int http=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok=http==200&&reply->error()==QNetworkReply::NoError&&!bytes->isEmpty()&&bytes->size()<=length;
        const QString message=http?QString("HTTP %1").arg(http):QString("网络错误 %1").arg(int(reply->error()));
        consume(job,ok?*bytes:QByteArray{},ok?QString{}:message);
    });
}
void Archive::consume(Job job,const QByteArray &body,QString failure){
    const int kind=job.kind,id=job.id;
    if(!failure.isEmpty()&&failure!="HTTP 404"&&job.attempt==0){
        if(failure=="HTTP 429"){finishRun("来源限流，稍后自动重试");return;}
        ++job.attempt;
        if(kind==0||kind==1)job.url.replace(indexUrl,legacy);
        queue(job);finishJob(true);return;
    }
    if(kind==0){
        const auto roles=parseIndex(body);
        if(!acceptIndex(roles)){finishRun(failure.isEmpty()?"目录不完整，沿用上次结果":failure+"，沿用上次结果");return;}
        auto sorted=roles;
        std::stable_sort(sorted.begin(),sorted.end(),[this](const Role &a,const Role &b){return records_.value(a.id).checked<records_.value(b.id).checked;});
        for(const auto &r:sorted){
            auto it=records_.constFind(r.id);if(it==records_.cend()||it->name!=r.name||it->face!=r.face)continue;
            if(!it->checked||now()-it->checked>=21*86400)
                queue({1,r.id,indexUrl+"/"+QString::number(r.id)+live});
            else scheduleImages(r.id);
        }
        finishJob(true);return;
    }
    if(kind==1){
        const bool ok=acceptDetail(id,body);if(ok)indexNames();scheduleImages(id);finishJob(ok);return;
    }
    if(kind==4){
        const auto url=wikiImage(records_.value(id).name,body);
        if(!url.isEmpty())queue({2,id,url});
        finishJob(!url.isEmpty());return;
    }
    if(!failure.isEmpty()||!storeImage(id,kind==3,job.url,body)){
        if(kind==2&&!isRover(id)&&job.url.startsWith(assets)){
            queue({4,id,wikiQuery(records_.value(id).name)});finishJob(true);return;
        }
        finishJob(false);return;
    }
    finishJob(true);
}
void Archive::finishJob(bool ok){
    ++done_;--inFlight_;if(!ok)++errors_;
    if(done_%6==0){commit();emit changed();}
    const auto pass=generation_;
    QTimer::singleShot(220,this,[this,pass]{if(pass==generation_)pump();});
}
void Archive::finishRun(QString issue){
    ++generation_;
    const auto active=active_;active_.clear();for(auto r:active)if(r)r->abort();
    jobs_.clear();inFlight_=0;
    if(issue.isEmpty()&&!ids().isEmpty()){
        checked_=now();
        if(errors_)issue=QString("有 %1 项暂未更新，已保留缓存").arg(errors_);
        if(!commit())issue="本次缓存未写入";
    }else if(issue.isEmpty())issue="没有可用的角色记录";
    indexNames();guard_.reset();busy_=false;error_=issue;
    emit changed();emit completed();
}

} // namespace okww::art

namespace okww::art {
namespace {
cv::Mat colorMat(const QImage &source){
    // Ignore RGB values under transparent pixels. Rescaling icons may
    // otherwise compare arbitrary hidden padding rather than the subject.
    const auto pixels=source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    cv::Mat input(pixels.height(),pixels.width(),CV_8UC4,const_cast<uchar*>(pixels.constBits()),size_t(pixels.bytesPerLine()));
    cv::Mat rgb;cv::cvtColor(input,rgb,cv::COLOR_BGRA2BGR);return rgb;
}
// Image-only reference search. These scores must never be used for switching
// a character, class selection, or any other control of the game.
Identity searchFaces(const QVector<Picture> &gallery,const QImage &image,bool crop,bool exactOnly=false){
    if(image.width()<20||image.height()<20||gallery.isEmpty()||image.width()>8192||image.height()>8192)return {};
    try {
        const auto mat=colorMat(image);
        cv::Mat patch;
        const double factor=(crop?33.:60.)/std::max(mat.rows,mat.cols);
        cv::resize(mat,patch,{},factor,factor,factor<1?cv::INTER_AREA:cv::INTER_LINEAR);
        if(patch.cols<17||patch.rows<17)return {};
        cv::Scalar mean,dev;cv::meanStdDev(patch,mean,dev);
        if(cv::norm(dev)<19.)return {};
        Identity best;double second=0.;
        static const QVector<int> loose{43,49,55,60,64,68,72,76,80,85,91,97,105,115};
        static const QVector<int> tight{60,63,66,70};
        static const QVector<int> exact{60};
        const auto &sizes=crop?loose:exactOnly?exact:tight;
        for(const auto &icon:gallery){
            if(icon.pixels.isNull())continue;
            const auto original=colorMat(icon.pixels);
            double highest=0.;
            for(const int size:sizes){
                if(size<patch.cols||size<patch.rows)continue;
                cv::Mat ref,result;cv::resize(original,ref,cv::Size(size,size),0,0,cv::INTER_AREA);
                cv::matchTemplate(ref,patch,result,cv::TM_CCOEFF_NORMED);
                double score=0.;cv::minMaxLoc(result,nullptr,&score);
                if(std::isfinite(score))highest=std::max(highest,score);
            }
            if(highest>best.score){second=best.score;best={icon.id,icon.name,highest,0.};}
            else if(highest>second)second=highest;
        }
        best.margin=best.score-second;
        if(best.score<(crop?.72:.81)||best.margin<(crop?.095:.10)){best.name.clear();best.id=0;}
        return best;
    }catch(const cv::Exception&){return {};}
}
}
Identity Archive::identify(const QVector<Picture>&gallery,const QImage& image){
    if(image.isNull())return {};
    auto direct=searchFaces(gallery,image,false,true);if(direct.id)return direct;
    auto inset=searchFaces(gallery,image,false);if(inset.id)return inset;
    auto patch=searchFaces(gallery,image,true);
    return patch.id||patch.score>inset.score?patch:inset;
}
QVector<Identity> Archive::identifyImage(const QVector<Picture>& gallery,const QImage& img){
    if(img.isNull())return {};
    const auto ratio=double(img.width())/img.height();
    if(ratio<1.72||ratio>1.83||img.width()<1152)return {identify(gallery,img)};
    QVector<Identity> out;
    for(int y:{498,760,1024}){
        // A small read-only sample at the three team positions in 16:9 UI.
        auto sample=img.copy(qRound(3539.*img.width()/3840),qRound((y-31.)*img.height()/2160),
                             qRound(76.*img.width()/3840),qRound(65.*img.height()/2160));
        out.push_back(searchFaces(gallery,sample,true));
    }
    return out;
}
} // namespace okww::art
