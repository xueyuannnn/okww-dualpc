#pragma once
#include "matrix_strategy.hpp"
#include "denia_matrix_portrait.hpp"
#include "suisui_tower_portrait.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPoint>
#include <QRect>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <QtEndian>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <cmath>

#include "matrix_observed_cards.hpp"
#include "matrix_stable_portraits.hpp"

// Screen-specific observations for the 16:9 Matrix formation views. Geometry
// uses a 2560 x 1440 reference grid. Pixels alone never authorize input: the
// runner also checks the current page, frame sequence and requested protocol.
namespace okww::runtime::raid::matrix {
inline bool supportedFrame(const cv::Mat &bgr){
    return bgr.type()==CV_8UC3&&bgr.cols>=1280&&bgr.rows>=720&&
           std::abs(qint64(bgr.cols)*9-qint64(bgr.rows)*16)<=16;
}
inline QRect rect(const cv::Mat &frame,int x,int y,int w,int h){
    const double sx=frame.cols/2560.,sy=frame.rows/1440.;
    return QRect(qRound(x*sx),qRound(y*sy),qRound(w*sx),qRound(h*sy)).intersected({0,0,frame.cols,frame.rows});
}
inline cv::Mat part(const cv::Mat &frame,int x,int y,int w,int h){
    const auto r=rect(frame,x,y,w,h);
    if(r.isEmpty())return {};
    return frame(cv::Rect(r.x(),r.y(),r.width(),r.height()));
}
inline int parseNumber(QString text,bool level){
    text=text.normalized(QString::NormalizationForm_KC).trimmed();
    text.remove(QRegularExpression("\\s+"));
    static const auto levels=QRegularExpression("^(?:(?:Lv[.]?|等级|等級)[:：]?)?([1-9][0-9]?)$",QRegularExpression::CaseInsensitiveOption);
    static const auto counts=QRegularExpression("^(?:⚡|剩余|剩餘)?([0-3])$");
    const auto match=(level?levels:counts).match(text);
    if(!match.hasMatch())return -1;
    const int n=match.captured(1).toInt();
    return n>90?-1:n;
}
inline QSet<int> resistances(QString text){
    text.remove(QRegularExpression("\\s+"));
    const QStringList names{"衍射","(?:导电|導電)","(?:热熔|熱熔)","冷凝","(?:气动|氣動)","(?:湮灭|湮滅)"};
    QSet<int> out;
    for(int i=0;i<names.size();++i)
        if(text.contains(QRegularExpression(names[i]+"(?:属性|屬性)?抗性(?!降低|下降|-|减|減)")))out.insert(i);
    return out;
}

// A read-only view of the user's existing, SHA-verified atlas head cache.
// No remote requests, UI-only portrait assets or writes to the combat registry.
class Faces {
    struct Face {QString id;cv::Mat feature,redGreen,blueGreen;bool towerCard=false,towerCircle=false,matrixCircle=false;};
    QList<Face> entries_;
    static QByteArray read(const QString &path,qint64 limit){
        const QFileInfo info(path);
        if(!info.isFile()||info.isSymLink()||info.size()<1||info.size()>limit)return {};
        QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};
        const auto bytes=f.read(limit+1);
        return bytes.size()<=limit?bytes:QByteArray{};
    }
    static bool dimensions(const QByteArray &b){
        if(b.size()<32)return false;
        const auto *p=reinterpret_cast<const uchar*>(b.constData());
        quint32 w=0,h=0;
        if(b.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))&&b.mid(12,4)=="IHDR"){
            w=qFromBigEndian<quint32>(p+16);h=qFromBigEndian<quint32>(p+20);
        }else if(b.startsWith("RIFF")&&b.mid(8,4)=="WEBP"&&quint64(qFromLittleEndian<quint32>(p+4))+8==quint64(b.size())){
            if(b.mid(12,4)=="VP8X"&&!(p[20]&2)){
                w=1+(qFromLittleEndian<quint32>(p+24)&0xffffff);
                h=1+quint32(p[27])+(quint32(p[28])<<8)+(quint32(p[29])<<16);
            }else if(b.mid(12,4)=="VP8L"&&p[20]==0x2f){
                const auto n=qFromLittleEndian<quint32>(p+21);
                w=1+(n&0x3fff);h=1+((n>>14)&0x3fff);
            }
        }
        return w==h&&w>=96&&w<=768;
    }
    struct Feature {cv::Mat gray,redGreen,blueGreen;};
    static cv::Mat standardized(const cv::Mat &image,double minimum){
        cv::Scalar avg,sigma;cv::meanStdDev(image,avg,sigma);
        if(sigma[0]<minimum)return {};
        cv::Mat unit;const auto dev=qMax(sigma[0],6.);
        image.convertTo(unit,CV_32F,1./(26.*dev),-avg[0]/(26.*dev));
        return unit;
    }
    static Feature feature(const cv::Mat &picture,double ratio=.60,double dx=0.,double dy=0.){
        if(picture.empty()||picture.type()!=CV_8UC3)return {};
        const int side=qRound(qMin(picture.cols,picture.rows)*ratio);
        if(side<12||side>qMin(picture.cols,picture.rows))return {};
        const int x=(picture.cols-side)/2+qRound(picture.cols*dx);
        const int y=(picture.rows-side)/2+qRound(picture.rows*dy);
        if(x<0||y<0||x+side>picture.cols||y+side>picture.rows)return {};
        cv::Mat reduced,gray,channels[3],redGreen,blueGreen;
        cv::resize(picture(cv::Rect(x,y,side,side)),reduced,{26,26},0,0,cv::INTER_AREA);
        cv::cvtColor(reduced,gray,cv::COLOR_BGR2GRAY);cv::split(reduced,channels);
        cv::subtract(channels[2],channels[1],redGreen,cv::noArray(),CV_32F);
        cv::subtract(channels[0],channels[1],blueGreen,cv::noArray(),CV_32F);
        return {standardized(gray,9.),standardized(redGreen,0.),standardized(blueGreen,0.)};
    }
  public:
    static QString directory(){
        return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("OKWW/CharacterAtlas/v1");
    }
    static QString atlasId(const Directory &roster,const QString &name,bool allowRoverAliases){
        const auto exact=roster.id(name);
        if(!exact.isEmpty()||!allowRoverAliases)return exact;
        static const QRegularExpression rover("^漂泊者[·・•](?:导电|導電|气动|氣動|衍射|湮灭|湮滅)$");
        return rover.match(name).hasMatch()?roster.id("漂泊者"):QString{};
    }
    int load(const Directory &roster,const QString &base=directory(),bool allowRoverAliases=false,bool matrixCircles=false,bool stableCircles=false){
        entries_.clear();
        const auto index=QJsonDocument::fromJson(read(base+"/index.json",5*1024*1024)).object();
        const QString url="https://api-v2.encore.moe/api/zh-Hans/character";
        const auto profiles=index.value("entries").toArray();
        if(index["schema"].toInt()!=1||index["source"]!=url+"?v=Live"||profiles.size()>512||
           QFileInfo(base).isSymLink()||QFileInfo(base+"/images").isSymLink())return 0;
        QHash<QString,int> counts;
        for(auto v:profiles)++counts[atlasId(roster,v.toObject()["name"].toString(),allowRoverAliases)];
        QSet<QString> loadedFaces;
        for(auto v:profiles){
            const auto row=v.toObject();const int number=row["id"].toInt();
            const auto id=atlasId(roster,row["name"].toString(),allowRoverAliases),hash=row["faceHash"].toString();
            const bool rover=allowRoverAliases&&id=="Rover";
            if(number<1000||number>=100000||id.isEmpty()||(!rover&&counts.value(id)!=1)||
               loadedFaces.contains(id+"/"+hash)||row["checked"].toInteger()<=0||
               row["source"]!=url+"/"+QString::number(number)+"?v=Live"||
               !QRegularExpression("^[a-f0-9]{64}$").match(hash).hasMatch())continue;
            const auto b=read(base+"/images/"+hash+".asset",6*1024*1024);
            if(!dimensions(b)||QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex()!=hash.toLatin1())continue;
            try{
                const cv::Mat bytes(1,int(b.size()),CV_8U,const_cast<char*>(b.constData()));
                const auto face=cv::imdecode(bytes,cv::IMREAD_COLOR);
                auto f=feature(face);
                if(!f.gray.empty()){entries_.append({id,f.gray,f.redGreen,f.blueGreen});loadedFaces.insert(id+"/"+hash);}
            }catch(const cv::Exception &){continue;}
        }
        if(allowRoverAliases){
            const auto addVerified=[&](const auto &calibrations,bool circle){
            for(const auto &verified:calibrations){
                const auto id=QString::fromLatin1(verified.id);
                if(roster.id(id)!=id||!std::any_of(entries_.cbegin(),entries_.cend(),
                   [&](const Face &f){return f.id==id;}))continue;
                const auto raw=QByteArray::fromBase64(verified.jpeg);
                if(raw.size()<1||raw.size()>64*1024||
                   QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex()!=verified.sha)continue;
                try{
                    const cv::Mat bytes(1,int(raw.size()),CV_8U,const_cast<char*>(raw.constData()));
                    const auto picture=cv::imdecode(bytes,cv::IMREAD_COLOR);
                    auto f=feature(picture);
                    if(!f.gray.empty())entries_.append({id,f.gray,f.redGreen,f.blueGreen,!circle,circle});
                }catch(const cv::Exception &){}
            }
            };
            addVerified(tower::rosterCalibrations,false);
            addVerified(tower::teamCalibrations,true);
        }
        if(matrixCircles&&roster.id("Denia")=="Denia"&&std::any_of(entries_.cbegin(),entries_.cend(),
           [](const Face &f){return f.id=="Denia";})){
            const auto raw=QByteArray::fromBase64(deniaCircle);
            if(dimensions(raw)&&QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex()==deniaCircleSha){
                try{
                    const cv::Mat bytes(1,int(raw.size()),CV_8U,const_cast<char*>(raw.constData()));
                    const auto f=feature(cv::imdecode(bytes,cv::IMREAD_COLOR));
                    if(!f.gray.empty())entries_.append({"Denia",f.gray,f.redGreen,f.blueGreen,false,false,true});
                }catch(const cv::Exception &){}
            }
        }
        if(matrixCircles)for(const auto &sample:matrixObservedCards){
            const auto id=QString::fromLatin1(sample.id);
            if(roster.id(id)!=id||!std::any_of(entries_.cbegin(),entries_.cend(),
               [&](const Face &f){return f.id==id;}))continue;
            const auto raw=QByteArray::fromBase64(sample.encoded);
            if(raw.isEmpty()||raw.size()>64*1024||QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex()!=sample.hash)continue;
            try{
                const cv::Mat bytes(1,int(raw.size()),CV_8U,const_cast<uchar*>(reinterpret_cast<const uchar*>(raw.constData())));
                const auto picture=cv::imdecode(bytes,cv::IMREAD_COLOR);
                if(picture.cols!=135||picture.rows!=135)continue;
                const auto f=feature(picture);
                if(!f.gray.empty())entries_.append({id,f.gray,f.redGreen,f.blueGreen,true,false,false});
            }catch(const cv::Exception &){}
        }
        if(matrixCircles&&stableCircles)for(const auto &sample:stableCircleSamples){
            const QString id=QString::fromLatin1(sample.id);
            if(roster.id(id)!=id||!std::any_of(entries_.cbegin(),entries_.cend(),
               [&](const Face &f){return f.id==id;}))continue;
            const auto raw=QByteArray::fromBase64(sample.png);
            if(!dimensions(raw)||raw.size()>64*1024||QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex()!=sample.sha)continue;
            try{
                const cv::Mat bytes(1,int(raw.size()),CV_8U,const_cast<char*>(raw.constData()));
                const auto picture=cv::imdecode(bytes,cv::IMREAD_COLOR);
                if(picture.cols!=111||picture.rows!=111)continue;
                const auto f=feature(picture);
                if(!f.gray.empty())entries_.append({id,f.gray,f.redGreen,f.blueGreen,false,false,true});
            }catch(const cv::Exception &){}
        }
        // Independently reviewed 1:1 crops for in-game alternate costumes.
        // The cache is local only and never populated by a network request.
        const auto local=base+"/verified-live";
        const auto extra=QJsonDocument::fromJson(read(local+"/manifest.json",128*1024)).object();
        const auto rows=extra["entries"].toArray();
        if(!QFileInfo(local).isSymLink()&&extra["purpose"]=="live-formation-alternates"&&extra["v"].toInt()==1&&rows.size()<=96)
            for(const auto &v:rows){
                const auto row=v.toObject();const auto id=roster.id(row["name"].toString()),hash=row["sha256"].toString();
                if(id.isEmpty()||!QRegularExpression("^[a-f0-9]{64}$").match(hash).hasMatch()||
                   !std::any_of(entries_.cbegin(),entries_.cend(),[&](const Face &face){return face.id==id;}))continue;
                const auto b=read(local+"/"+hash+".png",512*1024);
                if(!dimensions(b)||QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex()!=hash.toLatin1())continue;
                try{
                    const cv::Mat bytes(1,int(b.size()),CV_8U,const_cast<char*>(b.constData()));
                    const auto face=cv::imdecode(bytes,cv::IMREAD_COLOR);
                    auto f=feature(face);
                    if(!f.gray.empty())entries_.append({id,f.gray,f.redGreen,f.blueGreen});
                }catch(const cv::Exception &){continue;}
            }
        return int(entries_.size());
    }
    QString recognize(const cv::Mat &image,bool circular=false)const{
        if(entries_.size()<3)return {};
        QList<Feature> variants;
        for(double ratio:{.48,.54,.60,.66,.72})
            for(double dx:{-.06,0.,.06})for(double dy:{-.08,-.04,0.,.04,.08}){
                auto sample=feature(image,ratio,dx,dy);
                if(!sample.gray.empty())variants<<std::move(sample);
            }
        if(variants.isEmpty())return {};
        double best=-1,second=-1,monoBest=-1,monoSecond=-1;
        QString result,mono;
        QHash<QString,QPair<double,double>> scores;
        for(const auto &entry:entries_){
            double score=-1,m=-1;
            for(const auto &v:variants){
                const auto g=v.gray.dot(entry.feature);
                m=qMax(m,g);
                score=qMax(score,.884*g+.058*v.redGreen.dot(entry.redGreen)+.058*v.blueGreen.dot(entry.blueGreen));
            }
            // Card-specific images should only participate for a close
            // near-exact match. Do not let them win generic face similarities
            // or crowd out another identity as a weak runner-up.
            if(entry.towerCard&&(score<.81||m<.82))continue;
            if((entry.towerCircle||entry.matrixCircle)&&(!circular||score<.90||m<.91))continue;
            const auto prev=scores.value(entry.id,{-1.,-1.});
            scores[entry.id]={qMax(score,prev.first),qMax(m,prev.second)};
        }
        for(auto it=scores.cbegin();it!=scores.cend();++it){
            const auto score=it.value().first,m=it.value().second;
            if(score>best){second=best;best=score;result=it.key();}
            else second=qMax(second,score);
            if(m>monoBest){monoSecond=monoBest;monoBest=m;mono=it.key();}
            else monoSecond=qMax(monoSecond,m);
        }
        // Color and luminance must agree when using the shifted-crop recovery.
        // A nearby runner-up, e.g. an indistinguishable Rover variant, remains unknown.
        if(qEnvironmentVariable("OKWW_QA_ROLE_SCORES")=="1")
            qInfo().noquote()<<result<<mono<<"color"<<best<<second<<"gray"<<monoBest<<monoSecond;
        if(result!=mono)return {};
        const bool ordinary=best>=.675&&monoBest>=.69&&best-second>=.105&&monoBest-monoSecond>=.070;
        const bool distinct=best>=.645&&monoBest>=.655&&best-second>=.14&&monoBest-monoSecond>=.12;
        const bool circle=circular&&best>=.65&&monoBest>=.665&&best-second>=.103&&monoBest-monoSecond>=.04;
        return ordinary||distinct||circle?result:QString{};
    }
};

struct Card {QString id;int x=0,y=0;};
inline QList<Card> cards(const cv::Mat &frame,const Faces &faces){
    QList<Card> out;
    if(!supportedFrame(frame))return out;
    // Locate the divider between each square portrait and its dark level
    // strip, rather than assuming that scrolling lands at an integral row.
    cv::Mat reduced,gray;
    cv::resize(frame,reduced,{1280,720},0,0,cv::INTER_AREA);
    cv::cvtColor(reduced,gray,cv::COLOR_BGR2GRAY);
    cv::Mat colors[3],strongest;cv::split(reduced,colors);
    cv::max(colors[0],colors[1],strongest);cv::max(strongest,colors[2],strongest);
    for(int x:{142,354,566,778}){
        for(int y=200;y<=615;++y){
            const auto divider=strongest(cv::Rect(x/2+5,y,80,1));
            if(cv::countNonZero(divider>177)<64)continue;
            const auto bar=gray(cv::Rect(x/2+5,y+3,80,3));
            if(cv::countNonZero(bar<100)<153)continue;
            const int top=y*2-180;
            const auto id=faces.recognize(part(frame,x,top,180,180));
            if(id.isEmpty())continue;
            out.append({id,x,top});y+=96;
        }
    }
    return out;
}
// Exhausted cards are dimmed and their horizontal divider no longer meets
// the ordinary-card brightness detector. Anchor their position from the
// exact Lv. line, then require both the dark card's portrait and its isolated
// red fatigue badge. The callback must OCR a real zero; redness alone is not
// enough to rule a role out, and these cards are never used as click targets.
template<class Lines,class ReadDigit>
QList<Card> depletedCards(const cv::Mat &frame,const Faces &faces,const Lines &levels,ReadDigit &&readDigit){
    QList<Card> result;
    if(!supportedFrame(frame))return result;
    static const QRegularExpression levelLabel("^Lv[.]?\\s*[1-9][0-9]?$",QRegularExpression::CaseInsensitiveOption);
    const std::array<int,4> cols{142,354,566,778};
    for(const auto &line:levels){
        if(!levelLabel.match(line.text.normalized(QString::NormalizationForm_KC).trimmed()).hasMatch())continue;
        const auto pos=line.center();
        const int cx=qRound(pos.x()*2560./frame.cols), cy=qRound(pos.y()*1440./frame.rows);
        const auto column=std::min_element(cols.cbegin(),cols.cend(),[&](int a,int b){
            return qAbs(cx-(a+131))<qAbs(cx-(b+131));
        });
        const int x=*column,y=cy-202;
        if(qAbs(cx-(x+131))>40||y<215||y>1049)continue;
        const auto badge=part(frame,x+150,y+140,30,39);
        if(badge.empty())continue;
        int red=0;
        for(int row=0;row<badge.rows;++row)for(int col=0;col<badge.cols;++col){
            const auto pixel=badge.at<cv::Vec3b>(row,col);
            if(pixel[2]>105&&int(pixel[2])>int(pixel[1])+35&&int(pixel[2])>int(pixel[0])+38)++red;
        }
        if(red<badge.total()*.09||red>badge.total()*.43||
           readDigit(rect(frame,x+150,y+140,30,39))!=0)continue;
        QSet<QString> names;
        for(const int offset:{-6,0,6}){
            const auto portrait=part(frame,x,y+offset,180,180);
            const auto id=faces.recognize(portrait);
            if(!id.isEmpty())names.insert(id);
        }
        if(names.size()!=1)continue;
        const auto id=*names.constBegin();
        if(std::any_of(result.cbegin(),result.cend(),[&](const Card &c){return c.id==id;}))continue;
        result<<Card{id,x,y};
    }
    return result;
}
inline std::optional<int> scrollMarker(const cv::Mat &image){
    if(!supportedFrame(image))return {};
    const auto bar=part(image,991,247,22,958);
    if(bar.empty())return {};
    int first=-1,len=0;
    for(int y=0;y<bar.rows;++y){
        bool yellow=false;
        for(int x=0;x<bar.cols;++x){const auto p=bar.at<cv::Vec3b>(y,x);
            if(p[2]>=175&&p[1]>=150&&p[2]>p[0]+55&&p[1]>p[0]+50){yellow=true;break;}
        }
        if(yellow){if(first<0)first=y;++len;}
        else if(len>=12)break;
        else{first=-1;len=0;}
    }
    if(len<12)return {};
    return qRound(first*1000./bar.rows);
}
inline int tab(const cv::Mat &image){
    if(!supportedFrame(image))return -1;
    int selected=-1;
    for(int i=0;i<3;++i){
        const auto middle=274+i*278;
        auto a=cv::mean(part(image,middle-103,189,14,14));
        auto b=cv::mean(part(image,middle+89,189,14,14));
        const auto brightness=(a[0]+a[1]+a[2]+b[0]+b[1]+b[2])/6.;
        if(brightness<115)continue;
        if(brightness<155||selected!=-1)return -1;
        selected=i;
    }
    return selected;
}
inline QStringList team(const cv::Mat &image,const Faces &faces){
    if(!supportedFrame(image))return {};
    QStringList ids;
    for(int x:{1535,1708,1883}){
        QSet<QString> candidates;
        for(int shift:{0,-7,7,-13,13}){
            const auto id=faces.recognize(part(image,x-74,934+shift,148,148),true);
            if(!id.isEmpty())candidates.insert(id);
        }
        if(candidates.size()>1)return {};
        const auto name=candidates.isEmpty()?QString{}:*candidates.constBegin();
        if(name.isEmpty()){
            cv::Scalar mean,dev;
            cv::meanStdDev(part(image,x-46,966,28,30),mean,dev);
            if(qMax(dev[0],qMax(dev[1],dev[2]))>9.)return {};
        }
        ids<<name;
    }
    return ids;
}
inline bool matchesTeam(const QStringList &observed,const QStringList &expected){
    if(observed.size()!=3||expected.isEmpty()||expected.size()>3)return false;
    auto padded=expected;while(padded.size()<3)padded<<QString{};
    return observed==padded;
}
// Return -1 for contradictory/weak evidence and 0 when all four edges
// are confidently unlit. A disabled screen is not a failed card click.
inline int pending(const cv::Mat &frame){
    if(!supportedFrame(frame))return -1;
    int choice=0;
    for(int i=0;i<4;++i){
        cv::Mat gray;cv::cvtColor(part(frame,80+624*i,405,17,581),gray,cv::COLOR_BGR2GRAY);
        double best=0;
        for(int x=0;x<gray.cols;++x)
            best=qMax(best,double(cv::countNonZero(gray.col(x)>211))/gray.rows);
        if(best<.32)continue;
        if(best<.79||choice)return -1;
        choice=i+1;
    }
    return choice;
}
inline bool filled(const cv::Mat &frame){
    if(!supportedFrame(frame))return false;
    const auto cut=part(frame,2185,960,95,98);
    cv::Mat gray;cv::cvtColor(cut,gray,cv::COLOR_BGR2GRAY);
    gray.rowRange(gray.rows*38/100,gray.rows*62/100).setTo(0);
    gray.colRange(gray.cols*38/100,gray.cols*62/100).setTo(0);
    return cv::countNonZero(gray>155)>int(gray.total()*.045);
}

// Detect the finished Stable Protocol overview, not a team-row score of
// 4/4, an ongoing run, or a reset/retry dialog. No UI action is authorized.
template<class Read>
bool completedStableOverview(Read read) {
    const auto compact=[](QString s){
        return s.normalized(QString::NormalizationForm_KC).remove(QRegularExpression("\\s+"));
    };
    const auto has=[&](const QStringList &lines,const QString &pattern){
        const QRegularExpression re(pattern);
        for(const auto &s:lines)if(re.match(compact(s)).hasMatch())return true;
        return false;
    };
    const auto head=read(0.,0.,.42,.17,1.);
    if(!has(head,"(?:终焉矩阵|終焉矩陣|终焉矩陣)")||
       !has(head,"(?:稳态协议|穩態協議)")||has(head,"奇点扩张|奇點擴張"))return false;
    const auto actions=read(.51,.858,.995,.952,1.);
    if(!has(actions,"^(重置全部)$")||!has(actions,"^(重新挑战|重新挑戰)$")||
       has(actions,"^(?:开始挑战|開始挑戰|继续挑战|繼續挑戰|(?:⚡?1)?前往|确认|確認|取消)$"))return false;
    if(!has(read(.035,.655,.18,.702,1.),"^(当前进度|當前進度)$")||
       !has(read(.78,.145,.98,.209,1.),"^(挑战记录|挑戰紀錄|挑戰記錄)$")||
       !has(read(.09,.484,.29,.565,1.),"^(当前累计积分|當前累計積分)$"))return false;
    // Avoid the map pin on the left: it can OCR as Q or 9.
    const auto count=read(.076,.690,.123,.750,3.);
    return count.size()==1&&compact(count.first())=="4/4";
}

// Only called for opted-in, confirmed formation or settlement frames.
inline QString evidence(const QString &root,const cv::Mat &image,bool stable,int round,bool settlement){
    if(root.trimmed().isEmpty()||!QDir::isAbsolutePath(root)||image.empty()||round<=0)return {};
    const QDir dir(root+"/screenshots/matrix");
    if(QFileInfo(root+"/screenshots").isSymLink()||QFileInfo(dir.path()).isSymLink()||!dir.mkpath("."))return {};
    const auto name=QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz")+
        (stable?"-stable-":"-singularity-")+QString::number(round)+(settlement?"-result-":"-formation-")+
        QUuid::createUuid().toString(QUuid::Id128).left(10)+".png";
    std::vector<uchar> bytes;
    try{if(!cv::imencode(".png",image,bytes))return {};}catch(const cv::Exception&){return {};}
    QSaveFile out(dir.filePath(name));
    if(!out.open(QIODevice::WriteOnly)||out.write(reinterpret_cast<const char*>(bytes.data()),qint64(bytes.size()))!=qint64(bytes.size())||
       !out.commit())return {};
    return out.fileName();
}
} // namespace okww::runtime::raid::matrix
