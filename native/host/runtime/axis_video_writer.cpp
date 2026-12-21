
#include "axis_video_writer.hpp"
#include <QDir>
#include <QDateTime>
#include <cstring>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>
#include <opencv2/videoio.hpp>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace okww::runtime {
namespace {
bool nameOk(const QString &s){
    static const QRegularExpression rx(R"(^run-\d{8}-\d{6}-\d{3}-[a-f0-9]{12}\.json$)");
    return rx.match(s).hasMatch();
}
bool videoName(const QString &s){
    static const QRegularExpression rx(R"(^recent-[a-f0-9]{32}\.mp4$)");
    return rx.match(s).hasMatch();
}
QString folder(const QString &data, bool create){
    if(data.isEmpty()||QDir::fromNativeSeparators(data).startsWith("//"))return {};
    const auto base=QFileInfo(data).canonicalFilePath();
    if(base.isEmpty()||base.startsWith("//"))return {};
    for(const QString &rel:{QString("logs"),QString("logs/axis_videos")}){
        const auto p=base+"/"+rel;
        if(create&&!QDir().mkpath(p))return {};
        const QFileInfo f(p);
        if(!f.isDir()||f.isSymLink()||f.canonicalFilePath()!=p)return {};
    }
    return base+"/logs/axis_videos";
}
bool safeFile(const QString &path,qint64 max){
    const QFileInfo f(path);
    return f.isFile()&&!f.isSymLink()&&f.canonicalFilePath()==path&&f.size()>0&&f.size()<=max;
}
QJsonObject index(const QString &dir){
    const auto name=dir+"/latest.json";
    if(dir.isEmpty()||!safeFile(name,1024))return {};
    QFile file(name);
    if(!file.open(QIODevice::ReadOnly))return {};
    auto obj=QJsonDocument::fromJson(file.read(1024)).object();
    if(!nameOk(obj["run"].toString())||!videoName(obj["video"].toString())||
       !safeFile(dir+"/"+obj["video"].toString(),AxisVideoWriter::MaxBytes))return {};
    return obj;
}
bool copyFile(const QString &src,const QString &out,qint64 max){
    if(!safeFile(src,max)||QFileInfo::exists(out)||QFileInfo(out).isSymLink())return false;
    QFile input(src);QSaveFile target(out);
    if(!input.open(QIODevice::ReadOnly)||!target.open(QIODevice::WriteOnly))return false;
    const auto size=input.size();
    qint64 total=0;
    while(total<size){
        auto bytes=input.read(qMin<qint64>(size-total,1024*1024));
        if(bytes.isEmpty()||target.write(bytes)!=bytes.size())return false;
        total+=bytes.size();
    }
    return target.commit();
}
QString savedClip(const QString &dir,const QString &name){return dir+"/saved-"+name.chopped(5)+".mp4";}
QString savedRun(const QString &dir,const QString &name){return dir+"/saved-"+name;}
}
struct AxisVideoWriter::State{
    struct Sample {int tick;QImage frame;};
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<Sample> queue;
    bool ended=false;
    int duration=0;
};
AxisVideoWriter::AxisVideoWriter(const QString &data):data_(data){}
AxisVideoWriter::~AxisVideoWriter(){finish({},0.);}
void AxisVideoWriter::offer(double elapsed,quint64 version,const QImage &frame){
    if(!std::isfinite(elapsed)||elapsed<0||elapsed>=MaxSeconds||!version||
       version==version_||frame.isNull())return;
    const int tick=int(elapsed*Fps);
    if(tick<=offered_)return;
    if(!state_){
        // No work or output file before the first known game frame.
        if(tick>5*Fps)return;
        const auto dir=folder(data_,true);
        if(dir.isEmpty())return;
        next_=dir+"/pending-"+QUuid::createUuid().toString(QUuid::Id128)+".mp4";
        if(QFileInfo::exists(next_))return;
        state_=std::make_shared<State>();
        encoded_=QtConcurrent::run([state=state_,file=next_]{
            try {
                cv::VideoWriter encoder(file.toUtf8().constData(),cv::CAP_FFMPEG,
                    cv::VideoWriter::fourcc('m','p','4','v'),Fps,{640,360});
                if(!encoder.isOpened())return false;
                int next=0, samples=0;
                QImage previous;
                const auto push=[&](const QImage &img){
                    encoder.write(cv::Mat(img.height(),img.width(),CV_8UC3,
                        const_cast<uchar*>(img.constBits()),size_t(img.bytesPerLine())));
                    ++next;
                };
                for(;;){
                    State::Sample item;
                    {
                        std::unique_lock lock(state->mutex);
                        state->cv.wait(lock,[&]{return state->ended||!state->queue.empty();});
                        if(state->queue.empty()){
                            // Hold the last image only across the tail of a
                            // normal segment, never synthesize more than two seconds.
                            const int end=qMin(state->duration,next+2*Fps);
                            lock.unlock();
                            while(!previous.isNull()&&next<end)push(previous);
                            break;
                        }
                        item=std::move(state->queue.front());state->queue.pop_front();
                    }
                    if(previous.isNull())previous=item.frame;
                    if(item.tick-next>5*Fps)break;
                    while(next<item.tick)push(previous);
                    push(item.frame);++samples;
                    previous=std::move(item.frame);
                    if(QFileInfo(file).size()>MaxBytes-1024*1024)break;
                }
                encoder.release();
                if(samples<2||next<2||!safeFile(file,MaxBytes))return false;
                cv::VideoCapture check(file.toUtf8().constData(),cv::CAP_FFMPEG);
                cv::Mat decoded;
                return check.isOpened()&&check.read(decoded)&&!decoded.empty();
            }catch(...){return false;}
        });
    }
    if(encoded_.isFinished())return;
    // Fit the game image, retaining aspect ratio for a non-16:9 feed.
    QImage image(640,360,QImage::Format_BGR888);
    const auto resized=frame.scaled(image.size(),Qt::KeepAspectRatio,Qt::FastTransformation)
        .convertToFormat(QImage::Format_BGR888);
    if(resized.isNull()||image.isNull())return;
    image.fill(Qt::black);
    const int x=(640-resized.width())/2,y=(360-resized.height())/2;
    for(int n=0;n<resized.height();++n)
        std::memcpy(image.scanLine(n+y)+3*x,resized.constScanLine(n),3*resized.width());
    const std::lock_guard lock(state_->mutex);
    if(state_->queue.size()>=4)state_->queue.pop_front();
    state_->queue.push_back({tick,std::move(image)});
    version_=version;offered_=tick;
    state_->cv.notify_one();
}
bool AxisVideoWriter::finish(const QString &run,double seconds){
    if(!state_)return false;
    {
        const std::lock_guard lock(state_->mutex);
        state_->ended=true;
        state_->duration=std::isfinite(seconds)?int(qBound(0.,seconds,double(MaxSeconds))*Fps):0;
    }
    state_->cv.notify_one();
    bool valid=false;
    try{valid=encoded_.result();}catch(...){}
    state_.reset();
    const auto dir=folder(data_,false), pending=QFileInfo(next_).fileName(), name=QFileInfo(run).fileName();
    const QString filename="recent-"+pending.mid(8);
    const auto exact=!dir.isEmpty()&&pending.startsWith("pending-")&&videoName(filename)&&next_==dir+"/"+pending;
    if(!exact)return false;
    const auto discard=[&]{if(!QFileInfo(next_).isSymLink())QFile::remove(next_);return false;};
    if(!valid||!nameOk(name)||!safeFile(QFileInfo(run).canonicalFilePath(),16*1024*1024))return discard();
    QLockFile lock(dir+"/write.lock");
    if(QFileInfo(dir+"/write.lock").isSymLink()||!lock.tryLock(250))return discard();
    const auto published=dir+"/"+filename;
    if(!QFile::rename(next_,published))return discard();
    next_=published;
    QSaveFile manifest(dir+"/latest.json");
    const auto metadata=QJsonDocument(QJsonObject{{"run",name},{"video",filename}}).toJson(QJsonDocument::Compact);
    if(QFileInfo(manifest.fileName()).isSymLink()||!manifest.open(QIODevice::WriteOnly)||
       manifest.write(metadata)!=metadata.size()||!manifest.commit())return discard();
    // Only our own rolling files; pinned footage never matches this pattern.
    QDir videos(dir);
    for(const auto &f:videos.entryInfoList({"recent-*.mp4"},QDir::Files|QDir::NoSymLinks)){
        if(f.fileName()!=filename&&videoName(f.fileName()))
            QFile::remove(f.absoluteFilePath());
    }
    for(const auto &f:videos.entryInfoList({"pending-*.mp4"},QDir::Files|QDir::NoSymLinks)){
        if(videoName("recent-"+f.fileName().mid(8))&&f.lastModified().secsTo(QDateTime::currentDateTime())>3600)
            QFile::remove(f.absoluteFilePath());
    }
    return true;
}
QString AxisVideoWriter::latestRun(const QString &data){return index(folder(data,false))["run"].toString();}
QString AxisVideoWriter::clip(const QString &data,const QString &run,bool *saved){
    if(saved)*saved=false;
    const QString dir=folder(data,false);
    auto name=QFileInfo(run).fileName();
    if(name.startsWith("saved-"))name.remove(0,6);
    if(dir.isEmpty()||!nameOk(name))return {};
    const auto pin=savedClip(dir,name);
    if(safeFile(pin,MaxBytes)&&safeFile(savedRun(dir,name),16*1024*1024)){
        if(saved)*saved=true;
        return pin;
    }
    const auto item=index(dir);
    return item["run"].toString()==name ? dir+"/"+item["video"].toString() : QString{};
}
bool AxisVideoWriter::save(const QString &data,const QString &run){
    const QString dir=folder(data,false),name=QFileInfo(run).fileName();
    if(dir.isEmpty()||!nameOk(name)||QFileInfo(run).canonicalPath()!=QFileInfo(dir+"/../axis_runs").canonicalFilePath())return false;
    QLockFile lock(dir+"/write.lock");
    if(QFileInfo(dir+"/write.lock").isSymLink()||!lock.tryLock(250))return false;
    bool pinned=false;
    const auto src=clip(data,run,&pinned);
    if(pinned)return true;
    if(src.isEmpty()||!copyFile(src,savedClip(dir,name),MaxBytes))return false;
    if(copyFile(run,savedRun(dir,name),16*1024*1024))return true;
    QFile::remove(savedClip(dir,name));
    return false;
}
QStringList AxisVideoWriter::savedRuns(const QString &data){
    const QString dir=folder(data,false);
    QStringList out;
    if(dir.isEmpty())return out;
    for(const auto &f:QDir(dir).entryInfoList({"saved-run-*.json"},QDir::Files|QDir::NoSymLinks,QDir::Name|QDir::Reversed)){
        const auto name=f.fileName().mid(6);
        if(nameOk(name)&&safeFile(f.absoluteFilePath(),16*1024*1024)&&safeFile(savedClip(dir,name),MaxBytes))
            out<<f.absoluteFilePath();
    }
    return out;
}
} // namespace okww::runtime

