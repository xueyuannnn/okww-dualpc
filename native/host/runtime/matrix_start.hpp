#pragma once
#include "raid_exit.hpp"
#include <opencv2/imgproc.hpp>

namespace okww::runtime::raid::matrix {

inline std::optional<QPointF> keyMarker(const cv::Mat &frame){
    if(frame.type()!=CV_8UC3||frame.rows<720||frame.cols<1280)return {};
    const cv::Rect region(cv::Point(cvRound(frame.cols*.20),cvRound(frame.rows*.26)),
                          cv::Point(cvRound(frame.cols*.85),cvRound(frame.rows*.82)));
    cv::Mat hsv;
    cv::cvtColor(frame(region),hsv,cv::COLOR_BGR2HSV);
    const double scale=frame.rows/1080.;
    for(const bool ring:{true,false}){
        cv::Mat mask,labels,stats,centroids;
        // On the blue-lit floor the old "purple fill" joins the floor into one
        // huge component. The bright, lower-saturation outline stays distinct.
        if(ring){
            cv::inRange(hsv,cv::Scalar(130,65,246),cv::Scalar(141,129,255),mask);
            cv::morphologyEx(mask,mask,cv::MORPH_CLOSE,cv::getStructuringElement(cv::MORPH_RECT,{3,3}));
        }else cv::inRange(hsv,cv::Scalar(116,50,170),cv::Scalar(153,235,255),mask);
        const auto count=cv::connectedComponentsWithStats(mask,labels,stats,centroids,8,CV_32S);
        std::optional<QPointF> point;
        for(int i=1;i<count;++i){
            const auto r=stats.ptr<int>(i);
            const int x=r[0],y=r[1],w=r[2],h=r[3],area=r[4];
            if(x==0||y==0||x+w==region.width||y+h==region.height)continue;
            if(w<22*scale||w>44*scale||h<22*scale||h>44*scale||w<.85*h||w>1.18*h)continue;
            if(area<(ring?.10:.57)*w*h||area>(ring?.65:.83)*w*h)continue;
            const auto inner=hsv(cv::Rect(x+w/4,y+h/4,w-2*(w/4),h-2*(h/4)));
            cv::Mat white;cv::inRange(inner,cv::Scalar(0,0,225),cv::Scalar(179,41,255),white);
            if(cv::countNonZero(white)<.11*inner.total())continue;
            if(point)return {};
            point=QPointF((region.x+x+w*.5)/frame.cols,(region.y+y+h*.5)/frame.rows);
        }
        if(point)return point;
    }
    return {};
}

inline bool startScreenSafe(const sea::Screen &s){
    return exitflow::classify(s).state==exitflow::State::Unknown&&
        !sea::isSelector(s)&&!sea::isDetail(s)&&!sea::isMap(s)&&
        !sea::has(s,"退出确认")&&!sea::has(s,"退出副本")&&!sea::destructivePrompt(s);
}
inline std::optional<sea::Word> startAction(const sea::Screen &s){
    if(!startScreenSafe(s))return {};
    return sea::unique(s,[](const sea::Word &w){
        return w.x()>.55&&w.x()<.91&&w.y()>.40&&w.y()<.74&&
            (w.text=="开启挑战"||w.text=="开始挑战");
    });
}

// Same target centering path as reward pickup, with the target vertically
// calibrated to the floor-level Ray Key icon instead of the higher chest icon.
inline constexpr double keyGuideYOffset=.20;
inline constexpr double keyGuideXTolerance=.065;
enum class StartMove {Wait, Turn, Strafe, Forward, Follow, Interact, Stop};
struct StartDecision {StartMove action;double amount=0.;};

struct NearKey {
    QPointF position;
    int meters;
};
// At close range the glowing purple ring can blend with the blue floor.
// Anchor a small radial glyph check to the independently read distance.
inline std::optional<NearKey> nearKey(const sea::Screen &s,const cv::Mat &frame){
    if(!startScreenSafe(s)||exitflow::raidRetryPrompt(s)||!sea::rayKeyObjective(s)||
       frame.type()!=CV_8UC3||frame.rows<540||frame.cols<960)return {};
    const auto range=exitflow::at(s,.14,.45,.86,.82,"^[1-5]米$");
    if(!range)return {};
    const double scale=frame.rows/1080.;
    const int px=qRound(range->x()*frame.cols),py=qRound(range->y()*frame.rows);
    const int drift=qRound(13*scale),up=qRound(45*scale),rad=qRound(18*scale);
    const cv::Rect patch(px-drift-rad,py-up-rad,2*(drift+rad)+1,up+rad+1);
    if((patch&cv::Rect(0,0,frame.cols,frame.rows))!=patch)return {};
    cv::Mat hsv;cv::cvtColor(frame(patch),hsv,cv::COLOR_BGR2HSV);
    double best=0.; std::optional<NearKey> result;
    const int st=std::max(1,qRound(scale*2));
    for(int y=py-qRound(42*scale);y<=py-qRound(26*scale);y+=st)
        for(int x=px-drift;x<=px+drift;x+=st){
            int core=0,outer=0,white=0,darkPurple=0,halo=0;
            for(int dy=-rad;dy<=rad;++dy)for(int dx=-rad;dx<=rad;++dx){
                const double square=(dx*dx+dy*dy)/(scale*scale);
                const auto v=hsv.at<cv::Vec3b>(y+dy-patch.y,x+dx-patch.x);
                const bool purple=v[0]>=115&&v[0]<=150;
                if(square<=100){
                    ++core;white+=v[1]<=42&&v[2]>=224;
                    darkPurple+=purple&&v[1]>=105&&v[2]>=153;
                }else if(square>=169&&square<=289){
                    ++outer;halo+=purple&&v[1]>=45&&v[1]<=130&&v[2]>=244;
                }
            }
            const double w=double(white)/core,d=double(darkPurple)/core,h=double(halo)/outer;
            if(w<.15||w>.65||d<.22||h<.25)continue;
            if(const auto score=w+d+h;score>best){
                best=score;result=NearKey{QPointF(double(x)/frame.cols,double(y)/frame.rows),
                                          exitflow::text(range->text).left(1).toInt()};
            }
        }
    return result;
}
class NearKeyApproach {
    std::optional<NearKey> previous_;
    int nudges_=0;
public:
    void lose(){previous_.reset();}
    StartDecision step(const NearKey &cue) {
        const bool stable=previous_&&std::abs(previous_->position.x()-cue.position.x())<.055&&
            std::abs(previous_->position.y()-cue.position.y())<.070&&std::abs(previous_->meters-cue.meters)<=1;
        previous_=cue;
        if(!stable)return {StartMove::Wait};
        if(++nudges_>12)return {StartMove::Stop};
        previous_.reset();
        const auto offset=cue.position.x()-.50;
        if(std::abs(offset)>.052)
            // Close to the key the character must translate toward it, not
            // rotate past it. This uses the same lateral keys as walkToBox.
            return {StartMove::Strafe,std::copysign(std::clamp(std::abs(offset)*2.,.13,.32),offset)};
        return {StartMove::Forward,cue.meters>=3?.30:.17};
    }
};

// After a confirmed Matrix launch: keep local navigation bounded and require
// two independent frames of the prompt. An objective or icon alone cannot press F.
class KeySearch {
    int steps_=0,blindForward_=0,sweeps_=0,followAttempts_=0;
    bool sawObjective_=false,usedMarker_=false;
    std::optional<QPointF> lastPrompt_,lastMarker_;
  public:
    void missPrompt(){lastPrompt_.reset();}
    StartDecision step(bool safe,bool hud,bool objective,std::optional<QPointF> prompt,std::optional<QPointF> marker){
        if(!safe||++steps_>32)return {StartMove::Stop};
        if(!hud){lastPrompt_.reset();lastMarker_.reset();sawObjective_=false;return {StartMove::Wait};}
        if(prompt){
            const bool confirmed=lastPrompt_&&std::abs(lastPrompt_->x()-prompt->x())<.03&&
                std::abs(lastPrompt_->y()-prompt->y())<.03;
            lastPrompt_=prompt;
            if(confirmed)return {StartMove::Interact};
            return {StartMove::Wait};
        }
        lastPrompt_.reset();
        if(!objective){sawObjective_=false;lastMarker_.reset();return {StartMove::Wait};}
        const bool verifiedObjective=sawObjective_;
        sawObjective_=true;
        if(marker){
            const bool verifiedMarker=lastMarker_&&std::abs(lastMarker_->x()-marker->x())<.09&&
                std::abs(lastMarker_->y()-marker->y())<.12;
            lastMarker_=marker;
            if(!verifiedObjective||!verifiedMarker)return {StartMove::Wait};
            usedMarker_=true;
            if(++followAttempts_>5)return {StartMove::Stop};
            lastMarker_.reset();
            return {StartMove::Follow};
        }
        lastMarker_.reset();
        if(!verifiedObjective)return {StartMove::Wait};
        if(!usedMarker_&&blindForward_<4){++blindForward_;return {StartMove::Forward,.75};}
        constexpr double turns[]{280.,-560.,840.,-1120.,560.};
        if(sweeps_==5)return {StartMove::Stop};
        return {StartMove::Turn,turns[sweeps_++]};
    }
};
}
