#pragma once
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QtConcurrent>
#include <opencv2/videoio.hpp>
#include <opencv2/imgproc.hpp>
#include <memory>

namespace okww::axis {
// Read-only, opt-in local footage. Playback is driven by the recorded clock;
// the recording itself and the game are never changed or sent input. Keep at
// most one outstanding decode and coalesce seeks during scrubs.
struct Frame {
    QImage image;
    QString message;
};
struct Decoder {
    QString file;
    cv::VideoCapture stream;
    double rate=0;
    double frames=0;
    qint64 previous=-1;
    QImage cached;
    explicit Decoder(QString path):file(std::move(path)){}
    Frame read(double seconds) {
        try {
            if (!stream.isOpened()) {
                const QFileInfo path(file);
                const QStringList formats{"mp4","mkv","mov","avi"};
                if(!path.isFile() || path.canonicalFilePath().startsWith("//") ||
                   !formats.contains(path.suffix().toLower()))
                    return {{},"请选择本机的 MP4、MOV、MKV 或 AVI 文件。"};
                // Explicit media backend, never camera or URL input.
                if(!stream.open(path.canonicalFilePath().toUtf8().constData(),cv::CAP_FFMPEG))
                    return {{},"录像无法解码，请检查视频格式和 FFmpeg 组件。"};
                rate=stream.get(cv::CAP_PROP_FPS);
                frames=stream.get(cv::CAP_PROP_FRAME_COUNT);
            }
            if(!(rate>0&&rate<=1000))return {{},"录像帧率无效"};
            const auto next=qRound64(seconds*rate);
            if(next<0||(frames>0 && next>=frames)) return {{},"当前时刻在录像范围外"};
            if(next==previous&&!cached.isNull()) return {cached,{}};
            if(next<previous||next-previous>12) {
                if(!stream.set(cv::CAP_PROP_POS_FRAMES,double(next)))return {{},"此录像不支持跳转"};
            } else {
                for(auto i=previous+1; i<next; ++i)if(!stream.grab())return {{},"已到录像末尾"};
            }
            cv::Mat input;
            if(!stream.read(input)||input.empty()||input.type()!=CV_8UC3)return {{},"无法读取当前帧"};
            if(input.cols>1600||input.rows>1000) {
                const double scale=std::min(1600./input.cols,1000./input.rows);
                cv::resize(input,input,{},scale,scale,cv::INTER_AREA);
            }
            previous=next;
            cached=QImage(input.data,input.cols,input.rows,input.step,QImage::Format_BGR888).copy();
            return {cached,{}};
        } catch(const std::exception &) {
            return {{},"解码失败，已保留原始事件记录。"};
        }
    }
};

class LocalClip final : public QObject {
    std::shared_ptr<Decoder> decoder_;
    QFutureWatcher<Frame> *active_=nullptr;
    double latest_=0;
    bool pending_=false;
    void decode(){
        if(active_||!decoder_||!pending_) return;
        pending_=false;
        const auto decoder=decoder_;
        auto job=new QFutureWatcher<Frame>(this);
        active_=job;
        connect(job,&QFutureWatcher<Frame>::finished,this,[this,job,decoder]{
            const auto result=job->result();
            job->deleteLater();
            active_=nullptr;
            if(decoder_==decoder&&showFrame) showFrame(result);
            decode();
        });
        job->setFuture(QtConcurrent::run([decoder,at=latest_]{return decoder->read(at);}));
    }
  public:
    explicit LocalClip(QObject *parent):QObject(parent){}
    std::function<void(const Frame &)> showFrame;
    bool linked()const {return bool(decoder_);}
    QString source()const {return decoder_?decoder_->file:QString{};}
    void replace(const QString &path) {
        decoder_=path.isEmpty()?nullptr:std::make_shared<Decoder>(path);
        if(showFrame)showFrame({{},path.isEmpty()?QString{}:QString("正在读取本地录像…")});
        seek(latest_);
    }
    void seek(double at) {
        latest_=at;
        pending_=bool(decoder_);
        decode();
    }
};
} // namespace okww::axis
