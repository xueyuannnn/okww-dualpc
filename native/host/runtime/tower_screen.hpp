
#pragma once
#include "matrix_screen.hpp"

namespace okww::runtime::raid::tower {
// Normalized coordinates, restricted to the thin verified roster rail. Read
// both ends of the yellow thumb, not a guessed number of wheel ticks.
struct RosterThumb {
    double x=0., top=0., bottom=0.;
    bool atTop()const{return top<=.193;}
    bool atBottom()const{return bottom>=.846;}
    QPointF center()const{return {x,(top+bottom)/2};}
    QPointF moveToTop()const{return {x,.19+(bottom-top)/2};}
};
inline std::optional<RosterThumb> rosterThumb(const cv::Mat &frame){
    if(!matrix::supportedFrame(frame))return {};
    const int lo=qRound(.383*frame.cols),hi=qRound(.391*frame.cols);
    const int y0=qRound(.182*frame.rows),y1=qRound(.866*frame.rows);
    int best=0,start=0,end=0,bestX=0;
    for(int x=lo;x<=hi;++x){
        int streak=-1;
        for(int y=y0;y<=y1;++y){
            const auto bgr=frame.at<cv::Vec3b>(y,x);
            const bool yellow=bgr[2]>=185&&bgr[1]>=150&&bgr[2]>bgr[0]+66&&bgr[1]>bgr[0]+53;
            if(yellow&&streak<0)streak=y;
            if((!yellow||y==y1)&&streak>=0){
                const int until=yellow?y:y-1;
                if(until-streak>best){best=until-streak;start=streak;end=until;bestX=x;}
                streak=-1;
            }
        }
    }
    if(best<frame.rows*.06)return {};
    int xMin=bestX,xMax=bestX;
    for(int x=lo;x<=hi;++x){
        int yellow=0;
        for(int y=start;y<=end;++y){
            const auto px=frame.at<cv::Vec3b>(y,x);
            if(px[2]>=185&&px[1]>=150&&px[2]>px[0]+66&&px[1]>px[0]+53)++yellow;
        }
        if(yellow>=best*.90){xMin=qMin(xMin,x);xMax=qMax(xMax,x);}
    }
    return RosterThumb{(xMin+xMax)*.5/frame.cols,double(start)/frame.rows,double(end)/frame.rows};
}
// On a scrolled roster, OCR on the individual Lv labels provides a
// second geometry anchor when a dark or colored divider was not detected.
inline QList<matrix::Card> labelCards(const cv::Mat &frame,const matrix::Faces &faces,
                                      const QList<QPair<QString,QPointF>> &words){
    QList<matrix::Card> out;
    if(!matrix::supportedFrame(frame))return out;
    static const QRegularExpression level(R"(^Lv[.]?[1-9][0-9]{0,2}$)",QRegularExpression::CaseInsensitiveOption);
    for(const auto &word:words){
        auto text=word.first;text.remove(QRegularExpression(R"(\s+)"));
        if(!level.match(text).hasMatch())continue;
        const auto px=word.second.x()*2560.,py=word.second.y()*1440.;
        for(int x:{142,354,566,778}){
            if(px<x+76||px>x+204||py<395||py>1240)continue;
            const int y=qRound(py)-213;
            QSet<QString> found;
            for(int shift:{0,-10,10}){
                const auto match=faces.recognize(matrix::part(frame,x,y+shift,180,180));
                if(!match.isEmpty())found.insert(match);
            }
            if(found.size()==1)out<<matrix::Card{*found.constBegin(),x,y};
        }
    }
    return out;
}
struct SlotBadge {QRect area;QPointF card;};
inline QList<SlotBadge> selectedBadgeCells(const cv::Mat &frame){
    QList<SlotBadge> out;
    const auto bar=rosterThumb(frame);
    if(!bar||!bar->atTop())return out;
    // Exact top alignment is required; a gold selected border and the
    // separate number badge tie a greyed-out card to the verified team slot.
    for(int col=0;col<4;++col)for(int row=0;row<3;++row){
        const int x=131+212*col, y=263+254*row;
        const auto rail=matrix::part(frame,x-8,y+12,22,160);
        if(rail.empty())continue;
        int lines=0;
        for(int ry=0;ry<rail.rows;++ry){
            bool gold=false;
            for(int cx=0;cx<rail.cols;++cx){
                const auto px=rail.at<cv::Vec3b>(ry,cx);
                gold=gold||(px[2]>200&&px[1]>155&&px[2]>px[0]+60&&px[1]>px[0]+45);
            }
            if(gold)++lines;
        }
        if(lines<rail.rows*.44)continue;
        const auto badge=matrix::rect(frame,x+151,y-15,62,59);
        if(!badge.isEmpty())out<<SlotBadge{badge,{(x+93.)/2560.,(y+101.)/1440.}};
    }
    return out;
}
struct RosterSweep {
    enum Step { DragTop, Up, Down, Stop };
    bool toTop=true,dragged=false;
    int up=0,stalled=0;
    QString previous;
    Step next(const std::optional<RosterThumb> &thumb,const QString &visible){
        const QString frame=visible+(thumb?QString("|%1:%2").arg(qRound(thumb->top*1000)).arg(qRound(thumb->bottom*1000)):QString{});
        stalled=!frame.isEmpty()&&frame==previous?stalled+1:0;
        previous=frame;
        if(toTop){
            if((thumb&&thumb->atTop())||(!thumb&&up>=3&&stalled>=2)){
                stalled=0;toTop=false;
            }else{
                if(thumb&&!dragged){dragged=true;return DragTop;}
                if(up++<10)return Up;
                // Never assume top when the thumb still says we're below it.
                return Stop;
            }
        }
        if((thumb&&thumb->atBottom())||stalled>=3)return Stop;
        return Down;
    }
};
struct Edit {enum Kind {Done,Remove,Add,Unknown} kind=Unknown;QString id;QStringList after;};
// IDs are ordered by on-screen slot, not by roster sort order. Unknown and
// sparse observations never authorize an edit.
inline Edit nextEdit(const QStringList &have,const QStringList &wanted){
    if(wanted.isEmpty()||wanted.size()>3||have.size()>3||
       have.contains(QString{})||wanted.contains(QString{})||
       QSet<QString>(have.cbegin(),have.cend()).size()!=have.size()||
       QSet<QString>(wanted.cbegin(),wanted.cend()).size()!=wanted.size())return {};
    int prefix=0;
    while(prefix<have.size()&&prefix<wanted.size()&&have[prefix]==wanted[prefix])++prefix;
    if(have==wanted)return {Edit::Done,{},have};
    if(prefix<have.size())return {Edit::Remove,have.last(),have.mid(0,have.size()-1)};
    return {Edit::Add,wanted[prefix],have+QStringList{wanted[prefix]}};
}
inline std::optional<QStringList> team(const cv::Mat &frame,const matrix::Faces &faces){
    if(!matrix::supportedFrame(frame))return {};
    QStringList ids;
    bool empty=false;
    for(int x:{1386,1545,1700}){
        QSet<QString> found;
        for(int shift:{0,-9,9}){
            const auto crop=matrix::part(frame,x-66,1040+shift,132,132);
            const auto role=faces.recognize(crop,true);
            if(!role.isEmpty())found.insert(role);
        }
        if(found.size()>1)return {};
        if(found.isEmpty()){
            auto plate=matrix::part(frame,x-48,1081,21,30);
            if(plate.empty())return {};
            cv::Scalar avg,dev;cv::meanStdDev(plate,avg,dev);
            if(qMax(dev[0],qMax(dev[1],dev[2]))>11.||
                qMax(avg[0],qMax(avg[1],avg[2]))-qMin(avg[0],qMin(avg[1],avg[2]))>21.)return {};
            empty=true;
        }else{
            if(empty||ids.contains(*found.constBegin()))return {};
            ids<<*found.constBegin();
        }
    }
    return ids;
}
} // namespace okww::runtime::raid::tower

