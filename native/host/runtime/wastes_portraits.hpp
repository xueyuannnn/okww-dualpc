#pragma once
#include "wastes_read.hpp"
#include "matrix_screen.hpp"
#include <QDir>
#include <QImage>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QPointF>
#include <opencv2/imgproc.hpp>

namespace okww::runtime::raid::sea {
// Compare the six character positions in the verified record dialog.
// The fourth slot is a relic, not part of the roster. Empty or ambiguous
// portraits cannot authorize replacing a record.
inline bool sameRecordRoster(const cv::Mat &frame){
    if(!matrix::supportedFrame(frame))return false;
    cv::Mat image;cv::resize(frame,image,{1920,1080},0,0,cv::INTER_AREA);
    constexpr std::array<int,3> columns{509,623,734};
    for(int y:{459,579})for(int i=0;i<int(columns.size());++i){
        const auto part=[&](int x,int dy){return image(cv::Rect(x-28,y+dy-28,56,56));};
        const auto old=part(columns[i],0);
        cv::Scalar meanOld,stdOld,meanNew,stdNew;
        cv::meanStdDev(old,meanOld,stdOld);
        cv::meanStdDev(part(columns[i]+598,0),meanNew,stdNew);
        if(std::max({stdOld[0],stdOld[1],stdOld[2]})<19.||
           std::max({stdNew[0],stdNew[1],stdNew[2]})<19.)return false;
        const auto match=[&](int x){
            double best=255.;
            for(int dx=-8;dx<=8;dx+=2)for(int dy=-6;dy<=6;dy+=2)
                best=std::min(best,cv::norm(old,part(x+598+dx,dy),cv::NORM_L1)/(56.*56.*image.channels()));
            return best;
        };
        const auto correct=match(columns[i]);
        if(correct>21.)return false;
        for(int j=0;j<int(columns.size());++j)if(i!=j&&match(columns[j])<correct+9.)return false;
    }
    return true;
}
class Portraits {
    QHash<QString,cv::Mat> atlas_;
    cv::Mat gray_,frame_;
    Screen words_;
    matrix::Faces faces_;
    int liveFaces_=0;
    using Hit=std::pair<double,cv::Point>;
    static Hit locate(const cv::Mat &roi,const cv::Mat &face,int nominal){
        Hit best{-1,{}};
        for(int delta:{-3,0,3}){
            cv::Mat pattern,scores;
            const int n=nominal+delta;
            cv::resize(face,pattern,{n,n},0,0,cv::INTER_AREA);
            const int margin=n/5;
            const auto center=pattern(cv::Rect(margin,margin,n-2*margin,n-2*margin));
            if(center.cols>roi.cols||center.rows>roi.rows)continue;
            cv::matchTemplate(roi,center,scores,cv::TM_CCOEFF_NORMED);
            cv::Point at;double maximum;
            cv::minMaxLoc(scores,nullptr,&maximum,nullptr,&at);
            if(maximum>best.first)best={maximum,at+cv::Point(center.cols/2,center.rows/2)};
        }
        return best;
    }
    QString identify(const cv::Mat &roi,int width,double threshold)const{
        QString candidate;double first=-1,second=-1;
        for(auto it=atlas_.cbegin();it!=atlas_.cend();++it){
            auto confidence=locate(roi,it.value(),width).first;
            if(confidence>first){second=first;first=confidence;candidate=it.key();}
            else second=std::max(second,confidence);
        }
        return first>=threshold&&first-second>=.08?candidate:QString{};
    }
  public:
    Portraits(const QString &folder,const Directory &roster){
        const auto &ids=roster.ids;liveFaces_=faces_.load(roster);
        QFile manifest(QDir(folder).filePath("manifest.json"));
        if(!manifest.open(QIODevice::ReadOnly)||manifest.size()>128*1024)return;
        const auto proof=QJsonDocument::fromJson(manifest.readAll()).object();
        if(proof["purpose"]!="wastes-formation"||proof["v"].toInt()!=1)return;
        const auto approved=proof["sha256"].toObject();
        // Require a complete comparison set. A high score against a single
        // template with no runner-up is not an identification.
        if(ids.size()<3)return;
        for(const auto &id:ids){
            if(!id.contains(QRegularExpression("^[A-Za-z0-9_]{1,48}$")))continue;
            auto hash=approved.value(id).toString().toLatin1().toLower();
            QFile file(QDir(folder).filePath(id+".png"));
            if(hash.size()!=64||!file.open(QIODevice::ReadOnly)||file.size()>512*1024)continue;
            auto bytes=file.readAll();
            if(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()!=hash)continue;
            auto image=QImage::fromData(bytes,"PNG").convertToFormat(QImage::Format_Grayscale8);
            if(image.size()!=QSize(256,256))continue;
            cv::Mat matrix(image.height(),image.width(),CV_8UC1,image.bits(),image.bytesPerLine());
            atlas_[id]=matrix.clone();
        }
        if(atlas_.size()!=ids.size())atlas_.clear();
    }
    void update(const cv::Mat &frame,const Screen &words){
        frame_=frame;words_=words;gray_.release();
        if(atlas_.isEmpty()||frame.empty()||frame.cols<640||frame.rows<360||std::abs(double(frame.cols)/frame.rows-16./9.)>.04)return;
        if(frame.type()!=CV_8UC3&&frame.type()!=CV_8UC4)return;
        cv::Mat reduced;cv::resize(frame,reduced,{1280,720},0,0,cv::INTER_AREA);
        cv::cvtColor(reduced,gray_,frame.channels()==4?cv::COLOR_BGRA2GRAY:cv::COLOR_BGR2GRAY);
    }
    QStringList row(int side,double y)const{
        if(y<.2||y>.83)return {};
        if(gray_.empty()){
            if(liveFaces_<3||!matrix::supportedFrame(frame_))return {};
            QStringList names;
            const int side=qRound(frame_.cols*.051);
            for(double x:{.591,.648,.705}){
                const auto patch=frame_(cv::Rect(qRound(x*frame_.cols)-side/2,qRound(y*frame_.rows)-side/2,side,side));
                QSet<QString> candidates;
                for(double shift:{0.,-.007,.007,-.013,.013}){
                    const auto box=matrix::rect(frame_,qRound(x*2560)-65,qRound((y+shift)*1440)-65,130,130);
                    const auto hit=faces_.recognize(frame_(cv::Rect(box.x(),box.y(),box.width(),box.height())),true);
                    if(!hit.isEmpty())candidates.insert(hit);
                }
                if(candidates.size()==1)names<<*candidates.constBegin();
                else if(candidates.size()>1)names<<QString{};
                else{
                    // Empty slots have a small central profile icon on a low-texture circle.
                    // If the central crop has stronger portrait texture, preserve an unknown slot.
                    const int k=side/3;
                    cv::Scalar avg,dev;cv::meanStdDev(patch(cv::Rect(k,k,k,k)),avg,dev);
                    if(qMax(dev[0],qMax(dev[1],dev[2]))>38.)names<<QString{};
                }
            }
            return names;
        }
        QStringList names;
        const int top=int(std::round(y*720))-42;
        for(int x:{side?753:755,828,902}){
            const auto roi=gray_(cv::Rect(x-42,top,84,84));
            const auto name=identify(roi,72,.83);
            if(!name.isEmpty())names<<name;
        }
        return names;
    }
    std::optional<QPointF> card(const QString &id)const{
        if(gray_.empty()||!atlas_.contains(id)){
            if(liveFaces_<3||!matrix::supportedFrame(frame_))return {};
            const int size=qRound(frame_.cols*.068);
            const std::array<double,3> columns{.0805,.156,.2315};
            const QRegularExpression level("^(?:Lv|LV|lv)[.]?[1-9][0-9]?$");
            QList<QPointF> matches;
            for(const auto &w:words_){
                if(w.x()<.065||w.x()>.265||w.y()<.28||w.y()>.86||!level.match(w.text).hasMatch())continue;
                for(double x:columns){
                    if(std::abs(w.x()-x-.014)>.021)continue;
                    const int cx=qRound(x*frame_.cols);
                    const int cy=qRound((w.y()-.014)*frame_.rows)-size/2;
                    if(cy-size/2<qRound(.175*frame_.rows))continue;
                    const auto cut=frame_(cv::Rect(cx-size/2,cy-size/2,size,size));
                    if(faces_.recognize(cut)==id)matches<<QPointF(x,double(cy)/frame_.rows);
                }
            }
            return matches.size()==1?std::optional<QPointF>(matches.first()):std::nullopt;
        }
        const cv::Rect region(54,127,298,494);
        const auto found=locate(gray_(region),atlas_.value(id),86);
        if(found.first<.84)return {};
        const auto at=found.second+region.tl();
        if(at.y<155||at.y>593)return {};
        if(std::min({std::abs(at.x-104),std::abs(at.x-200),std::abs(at.x-297)})>12)return {};
        if(identify(gray_(cv::Rect(at.x-49,at.y-49,98,98)),86,.84)!=id)return {};
        return QPointF(at.x/1280.,at.y/720.);
    }
};
} // namespace okww::runtime::raid::sea
