#pragma once
#include "wastes_plan.hpp"
#include <QPointF>
#include <QRect>
#include <cmath>
#include <functional>

namespace okww::runtime::raid::sea {
// Pixel-independent OCR evidence. Coordinates are fractions of the captured
// game view, not the desktop. Never act on the first substring or a blind slot.
struct Word {
    QString text;
    QPointF at;
    bool scoped=false;
    double x()const{return at.x();}
    double y()const{return at.y();}
};
using Screen=QList<Word>;
inline QString clean(QString t){
    t=t.normalized(QString::NormalizationForm_KC).remove(QRegularExpression("\\s+"));
    static const QString original="戰隊詳覽無盡淵數鎖開載帶層敗錄確總積獲氣滅電熱鑄黃顧獎勵進複寫擊處關閉";
    static const QString simplified="战队详览无尽渊数锁开载带层败录确总积获气灭电热铸黄顾奖励进复写击处关闭";
    for(int i=0;i<original.size();++i)t.replace(original.at(i),simplified.at(i));
    return t;
}
inline bool has(const Screen &screen,const QString &part){
    return std::any_of(screen.begin(),screen.end(),[&](const auto &w){return w.text.contains(part);});
}
template<class F> inline std::optional<Word> unique(const Screen &screen,F condition){
    std::optional<Word> one;
    for(const auto &w:screen)if(condition(w)){
        if(one)return {};
        one=w;
    }
    return one;
}
inline bool isDetail(const Screen &screen){
    for(const auto &w:screen)if(w.x()<.45&&w.y()<.15&&w.text.contains("海域详情"))return true;
    return false;
}
inline bool isSelector(const Screen &screen){
    for(const auto &w:screen)if(w.x()<.45&&w.y()<.15&&w.text.contains("信物一览"))return true;
    return false;
}
inline bool tokenUnlockOverlay(const Screen &s){
    return unique(s,[](const Word &w){return w.x()>.35&&w.x()<.65&&w.y()>.29&&w.y()<.45&&w.text=="解锁信物";}).has_value();
}
inline std::optional<Word> tokenUnlockDismiss(const Screen &s){
    if(!tokenUnlockOverlay(s)||has(s,"取消")||has(s,"是否")||has(s,"重置")||has(s,"放弃")||has(s,"清空")||has(s,"覆盖"))return {};
    return unique(s,[](const Word &w){return w.x()>.39&&w.x()<.61&&w.y()>.79&&w.y()<.9&&w.text=="点击空白处关闭";});
}
inline bool seasonRecap(const Screen &s){
    return unique(s,[](const Word &w){return w.x()>.35&&w.x()<.65&&w.y()>.13&&w.y()<.27&&w.text=="上期回顾";}).has_value();
}
inline std::optional<Word> recapConfirm(const Screen &s){
    if(!seasonRecap(s)||has(s,"取消")||has(s,"是否")||has(s,"重置")||has(s,"放弃")||has(s,"清空")||has(s,"覆盖"))return {};
    const auto progress=unique(s,[](const Word &w){return w.x()>.34&&w.x()<.66&&w.y()>.22&&w.y()<.34&&w.text.contains("上期奖励进度");});
    if(!progress)return {};
    return unique(s,[](const Word &w){return w.x()>.40&&w.x()<.60&&w.y()>.84&&w.y()<.93&&w.text=="确定";});
}
inline bool isMap(const Screen &screen){
    return !tokenUnlockOverlay(screen)&&!seasonRecap(screen)&&unique(screen,[](const Word &w){return w.x()<.32&&w.y()<.14&&w.text.contains("冥歌海墟");}).has_value()&&!isDetail(screen)&&!isSelector(screen)&&!has(screen,"周期挑战")&&
        (has(screen,"海域")||has(screen,"湍渊")||has(screen,"海隙")||has(screen,"信物一览"));
}
inline bool destructivePrompt(const Screen &s){
    return (has(s,"重置")||has(s,"放弃")||has(s,"清空")||has(s,"覆盖"))&&(has(s,"取消")||has(s,"是否"));
}
inline bool rayKeyObjective(const Screen &s){
    return unique(s,[](const Word &w){return w.x()<.26&&w.y()>.19&&w.y()<.39&&
        (w.text=="与回音之钥交互开启挑战"||w.text=="與回音之鑰交互开启挑战");}).has_value();
}
inline bool rayKeyPrompt(const Screen &s){
    if(!rayKeyObjective(s)||isSelector(s)||isDetail(s)||has(s,"退出确认")||destructivePrompt(s))return false;
    return unique(s,[](const Word &w){return w.x()>.60&&w.x()<.85&&w.y()>.43&&w.y()<.68&&
        (w.text=="开启挑战"||w.text=="开始挑战");}).has_value();
}
inline bool lowerPortalGoal(const Screen &s){
    const auto objective=unique(s,[](const Word &w){return w.x()<.26&&w.y()>.19&&w.y()<.37&&
        (w.text=="前往下半海域"||w.text=="前往下半场海域");});
    return objective&&unique(s,[&](const Word &w){return w.x()<.25&&w.y()>objective->y()&&
        w.y()<objective->y()+.10&&w.text.contains(QRegularExpression("^上半得分:?\\d+$"));}).has_value();
}
inline bool lowerArenaReady(const Screen &s){
    return rayKeyObjective(s)&&unique(s,[](const Word &w){return w.x()<.26&&w.y()>.19&&w.y()<.38&&
        w.text.contains(QRegularExpression("^[一-龥]{2,8}[-·—]下半$"));}).has_value();
}
inline std::optional<Word> lowerPortalMeter(const Screen &s){
    if(!lowerPortalGoal(s))return {};
    return unique(s,[](const Word &w){return w.x()>.15&&w.x()<.85&&w.y()>.17&&w.y()<.67&&
        w.text.contains(QRegularExpression("^(?:[0-9]|[1-5][0-9])米$"));});
}
inline int levelLabel(const QString &s){
    if(s=="无尽湍渊")return endless;
    static const QRegularExpression exp("^(?:第)?([1-9]|1[01])(?:层)?$");
    return exp.match(s).captured(1).toInt();
}
// Known map card titles also identify the card when the stylized digit
// vanishes from OCR. Do not infer a missing digit from the neighboring score.
inline int knownMapLevel(const QString &name){
    if(name=="险滩"||name=="險灘")return 7;
    if(name=="涡流"||name=="渦流")return 8;
    if(name=="急潮")return 9;
    if(name=="狂澜"||name=="狂瀾")return 10;
    if(name=="海魇"||name=="海魘"||name=="海魔")return 11;
    return 0;
}
inline QString canonicalFloor11Name(int level,const QString &name){
    return level==11&&(name=="海魇"||name=="海魘"||name=="海魔")?QStringLiteral("海魇"):name;
}
inline bool sameFloorName(int level,const QString &a,const QString &b){
    return !a.isEmpty()&&!b.isEmpty()&&(a==b||canonicalFloor11Name(level,a)==canonicalFloor11Name(level,b));
}
inline bool mapCardName(const Word &w){
    return w.x()>.13&&w.x()<.78&&w.y()>.17&&w.y()<.90&&
        w.text.contains(QRegularExpression("^[一-龥]{2,6}$"))&&
        !w.text.contains(QRegularExpression("海域|海墟|刷新|奖励|积分|信物|记录|关卡|挑战|解锁|前往|选择|赛季|攻略|队伍"))&&
        w.text!="无尽湍渊";
}
inline QRect mapDigitCrop(const Word &label,int w,int h){
    const QRect area(qRound((label.x()-.033)*w),qRound((label.y()-.105)*h),
                      qRound(.066*w),qRound(.080*h));
    return area.intersected({0,0,w,h});
}
// Full-frame OCR sometimes misses a stylized standalone digit even when the
// card title below it is readable. Re-read only that card's tiny digit region.
// Returning a digit outside its verified title geometry does not add a target.
template<class Read> Screen enrichMapDigits(Screen screen,int width,int height,Read read){
    if(!isMap(screen)||destructivePrompt(screen)||seasonRecap(screen)||width<640||height<360)return screen;
    auto out=screen;
    const auto paired=[](const Word &digit,const Word &label){
        const auto dy=label.y()-digit.y();
        return levelLabel(digit.text)>0&&levelLabel(digit.text)<=last&&
            std::abs(digit.x()-label.x())<.038&&dy>.028&&dy<.105;
    };
    int reads=0;
    for(const auto &label:screen){
        if(!mapCardName(label)||std::any_of(out.begin(),out.end(),[&](const Word &w){return paired(w,label);}))continue;
        if(++reads>5)break;
        const auto area=mapDigitCrop(label,width,height);
        if(area.isEmpty())continue;
        const auto hits=read(area);
        const auto hit=unique(hits,[&](const Word &w){return paired(w,label);});
        if(!hit)continue;
        const auto id=levelLabel(hit->text);
        if(const int known=knownMapLevel(label.text);known&&known!=id)continue;
        if(std::any_of(out.begin(),out.end(),[&](const Word &w){
            return levelLabel(w.text)==id&&w.x()>.11&&w.x()<.83&&w.y()>.12&&w.y()<.89;
        }))continue;
        auto reread=*hit;
        reread.scoped=true;
        out<<reread;
    }
    return out;
}
inline std::optional<int> sRankRequirement(int level){
    if(level>=1&&level<=6)return 1600;
    if(level>=7&&level<=8)return 2500;
    if(level>=9&&level<=11)return 3500;
    if(level==endless)return 4500;
    return {};
}
inline std::optional<bool> displayedRecordRank(const Screen &s,QPointF score){
    static const QRegularExpression rank("^(?:(?:SSS|SS|S|A|B|C|D)(?:级|评级)?|(?:评级|评价):(?:SSS|SS|S|A|B|C|D))$");
    const auto value=unique(s,[&](const Word &w){
        const auto relative=w.at-score;
        return std::abs(relative.x())<.074&&relative.y()>-.120&&relative.y()<.022&&
               rank.match(clean(w.text)).hasMatch();
    });
    if(!value)return {};
    auto label=clean(value->text);
    if(label.contains(':'))label=label.section(':',1);
    return label.startsWith('S');
}
inline bool reachesS(int level,int score,std::optional<bool> shown={}){
    if(shown)return *shown;
    const auto cutoff=sRankRequirement(level);
    return cutoff&&score>=*cutoff;
}
struct StageRecord {Word label;int score=0;std::optional<bool> shownS;};
inline std::optional<StageRecord> mapRecord(const Screen &screen,int level){
    if(!isMap(screen)||level<1||level>last||destructivePrompt(screen)||seasonRecap(screen))return {};
    const auto label=unique(screen,[&](const Word &w){
        if(w.x()<=.14||w.x()>=.72||w.y()<=.18||w.y()>=.87||
           !w.text.contains(QRegularExpression("^[一-龥]{2,6}$"))||
           w.text.contains(QRegularExpression("海域|海墟|刷新|奖励|积分|信物|记录")))return false;
        const int alias=knownMapLevel(w.text);
        if(alias&&alias!=level)return false;
        int numbers=0,matched=0;
        for(const auto &n:screen){
            const int digit=levelLabel(n.text);
            const double gap=w.y()-n.y();
            if(!digit||std::abs(n.x()-w.x())>.041||gap<.028||gap>.108)continue;
            ++numbers;if(digit==level)++matched;
        }
        return numbers?(numbers==1&&matched==1):alias==level;
    });
    if(!label)return {};
    static const QRegularExpression scoreRe("^积分:([0-9]{1,8})$");
    const auto score=unique(screen,[&](const Word &w){
        const double dx=w.x()-label->x();
        return dx>.145&&dx<.26&&std::abs(w.y()-label->y())<.038&&scoreRe.match(w.text).hasMatch();
    });
    if(!score)return {};
    const int value=scoreRe.match(score->text).captured(1).toInt();
    if(value<=0)return {};
    return StageRecord{*label,value,displayedRecordRank(screen,score->at)};
}
// A real clear badge has both a green disk and a pale check, not just a
// nearby rank glyph or green background. Pixel accessor returns RGB.
template<class Pixel> bool completionBadge(QPointF label,int width,int height,Pixel pixel){
    if(width<=0||height<=0||std::abs(double(width)/height-16./9.)>.04)return false;
    const int x=int(std::lround((label.x()-.0302)*width)), y=int(std::lround((label.y()-.0185)*height));
    const int reach=std::max(4,int(std::lround(height/90.)));
    if(x<reach||x+reach>=width||y<reach||y+reach>=height)return false;
    int green=0,pale=0;
    for(int j=y-reach;j<=y+reach;++j)for(int i=x-reach;i<=x+reach;++i){
        const auto [r,g,b]=pixel(i,j);
        if(g>110&&g>r+28&&g>b+45)++green;
        if(std::min({r,g,b})>177&&std::max({r,g,b})-std::min({r,g,b})<92)++pale;
    }
    const int area=(2*reach+1)*(2*reach+1);
    return green*100>=43*area&&pale*100>=6*area;
}
struct Landmark {QString name;QPointF target;bool scoped=false;};
inline std::optional<Landmark> ship(const Screen &screen,int level){
    if(!isMap(screen)||level<1||level>endless)return {};
    const auto number=unique(screen,[&](const Word &w){
        return w.x()>.11&&w.x()<.83&&w.y()>.12&&w.y()<.89&&levelLabel(w.text)==level;
    });
    if(!number){
        // Still allow an unfinished card with one of the exact observed names.
        const auto label=unique(screen,[&](const Word &w){
            return knownMapLevel(w.text)==level&&w.x()>.14&&w.x()<.72&&w.y()>.22&&w.y()<.90;
        });
        if(!label)return {};
        for(const auto &w:screen){
            const int digit=levelLabel(w.text);
            if(digit&&digit!=level&&std::abs(w.x()-label->x())<.041&&
               label->y()-w.y()>.028&&label->y()-w.y()<.108)return {};
        }
        const QPointF target=label->at+QPointF(.115,-.077);
        if(target.x()>.85||target.y()<.145||target.y()>.85||(target.x()<.31&&target.y()>.576))return {};
        return Landmark{canonicalFloor11Name(level,label->text),target};
    }
    const bool infinite=level==endless;
    const auto pt=number->at+(infinite?QPointF(.098,-.128):QPointF(.115,-.019));
    if(pt.x()<.11||pt.x()>.85||pt.y()<.145||pt.y()>.85||(pt.x()<.31&&pt.y()>.576))return {};
    QString name;
    if(infinite)name=number->text;
    else{
        const auto label=unique(screen,[&](const Word &w){
            return w.y()-number->y()>.035&&w.y()-number->y()<.09&&std::abs(w.x()-number->x())<.065&&
                !w.text.contains(QRegularExpression("海域|海墟|刷新|奖励|积分|信物|记录"))&&
                w.text.contains(QRegularExpression("^[一-龥]{2,6}$"));
        });
        if(label)name=canonicalFloor11Name(level,label->text);
        // A stray 9/10 in the rewards panel isn't a level marker.
        if(name.isEmpty()&&!number->text.contains("层"))return {};
    }
    return Landmark{name,pt,number->scoped};
}
inline int mapDirection(const Screen &screen,int level){
    if(!isMap(screen)||seasonRecap(screen)||destructivePrompt(screen)||level<1||level>endless)return 0;
    int nearest=0;double distance=1.;
    std::optional<double> targetY;
    for(const auto &w:screen){
        if(w.x()<=.14||w.x()>=.77||w.y()<=.045||w.y()>=.92)continue;
        const int named=knownMapLevel(w.text);
        if(!named)continue;
        // Unlike a lone stylized digit, the exact landmark remains legible
        // as the card scrolls off an edge. Only use the name if any adjacent
        // floor number agrees. This evidence moves the map, never clicks.
        bool contradicted=false;
        for(const auto &tag:screen){
            const int digit=levelLabel(tag.text);
            const auto gap=w.y()-tag.y();
            if(digit&&digit!=named&&std::abs(w.x()-tag.x())<.041&&gap>.028&&gap<.108){
                contradicted=true;break;
            }
        }
        if(contradicted)continue;
        if(named==level){
            if(targetY)return 0;
            targetY=w.y();
        }else{
            const double d=std::abs(w.y()-.50);
            if(d<distance){nearest=named;distance=d;}
        }
    }
    if(targetY){
        // If the target is visible only at an edge (not safe to click),
        // move that same card toward the center. No neighboring click.
        if(*targetY<.23)return 1;
        if(*targetY>.76)return -1;
        return 0;
    }
    // Prefer verified named landmarks when OCR drops/misreads the styled
    // digits; otherwise retain navigation for maps without those names.
    if(nearest)return nearest<level?-1:1;
    for(const auto &w:screen){
        if(w.x()<=.11||w.x()>=.83||w.y()<=.12||w.y()>=.89)continue;
        const int n=levelLabel(w.text);
        const double d=std::abs(w.y()-.5);
        if(n&&d<distance){distance=d;nearest=n;}
    }
    if(nearest==level)return 0;
    if(nearest)return nearest<level?-1:1;
    // Match the current zone header, not the "再生海域奖励" footer.
    const auto area=unique(screen,[](const Word &w){
        return w.x()<.25&&w.y()>.08&&w.y()<.18&&
            (w.text=="再生海域-海隙"||w.text=="禁忌海域");
    });
    if(area&&area->text=="再生海域-海隙"&&level<9)return 1;
    if(area&&area->text=="禁忌海域"&&level>=9)return -1;
    if(has(screen,"无尽湍渊")&&level!=endless)return 1;
    return 0;
}
// Try a short directed search, then explicitly sweep earlier and later
// sections. Searching only scrolls a verified map; it never clicks a guess.
struct MapSearch {
    int directed=0,swept=0,lastHint=0;
    int next(int hint){
        if(swept==0&&hint&&directed<6){
            const int step=(lastHint&&lastHint==-hint)?5:11;
            lastHint=hint;
            ++directed;
            return hint*step;
        }
        if(swept>=36)return 0;
        return swept++<12?8:-8;
    }
};
struct Detail {
    std::array<double,2> teamY{};
    std::array<QSet<int>,2> enemies{};
    std::array<bool,2> noEnemyTraits{};
    QString confirmedName;
};
inline std::optional<Detail> detail(const Screen &screen,const Landmark &ship,int level){
    if(!isDetail(screen))return {};
    bool checked=false;
    Detail d;
    bool weakUpper=false;
    bool exactUpper=false;
    QString upperPrefix;
    for(const auto &w:screen){
        if(w.text.startsWith("第")&&w.text.endsWith("层")&&levelLabel(w.text)){
            if(levelLabel(w.text)!=level)return {};
            checked=true;
        }
        if(!ship.name.isEmpty()&&sameFloorName(level,w.text,ship.name))checked=true;
    }
    for(int i=0;i<2;++i){
        const auto title=unique(screen,[&](const Word &w){
            return w.x()>.30&&w.text.endsWith(halves[i])&&w.y()>(i?.39:.1)&&w.y()<(i?.63:.34);
        });
        if(!title)return {};
        auto prefix=title->text.chopped(2).remove(QRegularExpression("[—一~_-]+$"));
        if(!ship.name.isEmpty()&&!prefix.isEmpty()&&!sameFloorName(level,prefix,ship.name)&&level!=endless)return {};
        if(!prefix.isEmpty()&&sameFloorName(level,prefix,ship.name))checked=true;
        if(level==endless&&prefix!=sea::title(endless)) return {};
        if(i==0){
            exactUpper=prefix==sea::title(endless);
            upperPrefix=prefix;
        }else if(sameFloorName(level,prefix,upperPrefix)&&QRegularExpression("^[一-龥]{2,8}$").match(prefix).hasMatch()){
            d.confirmedName=canonicalFloor11Name(level,prefix);
        }
        const auto team=unique(screen,[&](const Word &w){
            const bool weak=i==0&&!ship.name.isEmpty()&&sameFloorName(level,prefix,ship.name)&&w.x()>.36&&w.x()<.49&&
                (w.text=="队伍"||w.text=="队伍-"||w.text=="队伍—");
            // The captured Endless roster frame drops only the final 二.
            // Require both exact half headers, the upper row, and the lower
            // recommended-level subtitle at the same row geometry.
            const bool weakLower=i==1&&level==endless&&exactUpper&&
                w.text=="队伍"&&w.x()>.36&&w.x()<.49&&
                std::abs(w.y()-(d.teamY[0]-.018)-.32)<.035&&
                unique(screen,[&](const Word &sub){
                    return std::abs(sub.x()-w.x())<.06&&sub.y()-w.y()>.016&&
                        sub.y()-w.y()<.052&&sub.text=="推荐等级100";
                }).has_value();
            return w.x()>.30&&w.x()<.6&&(weak||weakLower||w.text==(i?"队伍二":"队伍一"))
                &&w.y()-title->y()>.118&&w.y()-title->y()<.25;
        });
        if(!team)return {};
        if(i==0)weakUpper=team->text!="队伍一";
        if(i==1&&weakUpper&&(!sameFloorName(level,prefix,ship.name)||std::abs(team->y()-(d.teamY[0]-.018)-.33)>.075))return {};
        d.teamY[i]=team->y()+.018;
        for(const auto &w:screen){
            if(w.x()<.30||w.y()-title->y()<.021||w.y()-title->y()>.095)continue;
            for(int e=0;e<6;++e)if(w.text.contains(elements[e]+"抗性"))d.enemies[i]<<e;
            if(w.x()<.52&&w.y()-title->y()<.066&&
               QRegularExpression(R"(^怪物特性[：:\s]*无$)").match(w.text).hasMatch())
                d.noEnemyTraits[i]=true;
        }
    }
    if(!checked)return {};
    if(ship.name.isEmpty()&&d.confirmedName.isEmpty())return {};
    return d;
}
enum class TokenSlot {Unknown,Empty,Equipped};
// The actual detail slot has an approximately 92 px tile at 1080p. Detect the
// neutral + before considering colored/bright icon content, never action OCR.
template<class Pixel> TokenSlot readTokenSlot(double row,int width,int height,Pixel pixel){
    if(width<=0||height<360||std::abs(double(width)/height-16./9.)>.04||row<.32||row>.80)return TokenSlot::Unknown;
    const double scale=height/1080.;
    const int cx=int(std::lround(.8506*width)),cy=int(std::lround(row*height));
    auto rgb=[&](int x,int y){return pixel(cx+int(std::lround(x*scale)),cy+int(std::lround(y*scale)));};
    auto white=[&](int x,int y){
        const auto [r,g,b]=rgb(x,y);return std::min({r,g,b})>=164&&std::max({r,g,b})-std::min({r,g,b})<=65;
    };
    // A plain/dim tile or a transition without the cross is not proof of a
    // token. Require a bright, textured item centered within the tile.
    int bright=0,colored=0,dark=0;
    for(int y=-21;y<=21;y+=2)for(int x=-21;x<=21;x+=2){
        const auto [r,g,b]=rgb(x,y);const int hi=std::max({r,g,b}), lo=std::min({r,g,b});
        if((r+g+b)/3>=143)++bright;
        if(hi>=135&&hi-lo>=34)++colored;
        if(hi<115)++dark;
    }
    bool tierBar=false;
    // Item rarity draws a continuous colored strip near the tile bottom.
    // The genuine coin contains a pale central cross-like engraving.
    for(int y=30;y<=58;++y){
        int coloredRun=0;
        for(int x=-34;x<=34;x+=2){
            const auto [r,g,b]=rgb(x,y);
            if(std::max({r,g,b})>=120&&std::max({r,g,b})-std::min({r,g,b})>=39)++coloredRun;
        }
        if(coloredRun>=29){tierBar=true;break;}
    }
    // Blue flags have a saturated rarity strip but a deliberately dark
    // icon. The interior artwork is chromatic without being bright.
    if(tierBar&&(bright>=58||colored>=34))return TokenSlot::Equipped;
    for(int dx=-4;dx<=4;dx+=2)for(int dy=-14;dy<=14;dy+=2){
        const int arms=int(white(dx-6,dy))+int(white(dx+6,dy))+int(white(dx,dy-6))+int(white(dx,dy+6));
        const int corners=int(white(dx-6,dy-6))+int(white(dx+6,dy-6))+int(white(dx-6,dy+6))+int(white(dx+6,dy+6));
        if(arms==4&&corners<=1&&white(dx,dy))return TokenSlot::Empty;
    }
    return bright>=58&&(colored>=36||bright>=110)&&dark>=18?TokenSlot::Equipped:TokenSlot::Unknown;
}
inline std::optional<Word> action(const Screen &s,const QStringList &allowed,double xmin=.7,double ymin=.83){
    return unique(s,[&](const Word &w){return w.x()>=xmin&&w.x()<.98&&w.y()>ymin&&w.y()<.975&&allowed.contains(w.text);});
}
inline bool selectorTitleWord(const Word &w){
    static const QRegularExpression hud("^(?:CPU|GPU|FPS|PC|RTT|PING)|利用率|帧延迟|渲染延迟|平均延迟",
                                        QRegularExpression::CaseInsensitiveOption);
    return w.x()>.68&&w.x()<.96&&w.y()>.126&&w.y()<.188&&w.text!="信物"&&
           !w.text.contains(hud)&&w.text.contains(QRegularExpression("[\\x{4e00}-\\x{9fff}]{2}"));
}
inline QString selectorName(const Screen &screen){
    const auto heading=unique(screen,selectorTitleWord);
    return heading?heading->text:QString{};
}
// OCR reads a long dash in names such as “编造者—长夜孤灯” as 一.
// Tolerate it only in the known delimiter position, never in either name part.
inline QPair<QString,QString> tokenNameParts(const QString &name){
    static const QRegularExpression delimiter("[-‐‑‒–—―－]");
    const auto pos=delimiter.match(name);
    if(!pos.hasMatch())return {};
    return {normalized(name.left(pos.capturedStart())),normalized(name.mid(pos.capturedEnd()))};
}
inline bool tokenTitleMatches(const QString &seen,const QString &expected){
    const auto actual=normalized(seen),target=normalized(expected);
    if(actual.isEmpty()||target.isEmpty())return false;
    if(actual==target)return true;
    const auto [left,right]=tokenNameParts(expected);
    return !left.isEmpty()&&!right.isEmpty()&&actual==left+"一"+right;
}
inline bool tokenPreviewHint(const QString &seen,const QString &expected){
    const auto actual=normalized(seen),target=normalized(expected);
    if(actual.size()<2||target.isEmpty())return false;
    if(target.startsWith(actual)||tokenTitleMatches(seen,expected))return true;
    const auto [left,right]=tokenNameParts(expected);
    return !left.isEmpty()&&!right.isEmpty()&&(left+"一"+right).startsWith(actual);
}
inline bool rejected(const Screen &s){
    return has(s,"数量不足")||has(s,"未解锁")||has(s,"次数不足");
}
inline std::optional<int> count(const QString &text){
    static const QRegularExpression n("^(?:剩余(?:次数)?[:：]?)?([012])(?:/2|次)?$");
    const auto m=n.match(text);
    if(m.hasMatch())return m.captured(1).toInt();
    if(text=="∞"||text=="不限次数"||text=="无限次")return -1;
    return {};
}
// The counter is a tiny badge near the bottom-right of the icon. Keep the
// crop tied to the verified card, not to the currently selected right panel.
inline QRect selectorCountCrop(QPointF center,int width,int height){
    const double x=center.x()+.024,y=center.y()+.030;
    if(width<640||height<360||x<.07||x>.63||y<.15||y>.90)return {};
    return QRect(int(std::lround(x*width-width*.010)),int(std::lround(y*height-height*.015)),
                 int(std::lround(width*.021)),int(std::lround(height*.031)));
}
struct Cell {
    int tier=0,column=0;
    QString name;
    QPointF at;
    std::optional<int> left;
    bool visual=false;
};
using CardVisible=std::function<bool(int,QPointF)>;
// An unnamed card is previewable only when the tier bar was actually seen
// inside the visible list. These are hue tests for card chrome, not item IDs.
template<class Pixel> bool pickerCardStripe(int tier,QPointF pt,int width,int height,Pixel pixel){
    if(tier<0||tier>3||width<640||height<360||std::abs(double(width)/height-16./9.)>.05||
       pt.x()<.075||pt.x()>.57||pt.y()<.19||pt.y()>.804)return false;
    for(int dy=36;dy<=57;dy+=2){
        int matches=0;
        for(int dx=-48;dx<=48;dx+=4){
            const int x=qRound(pt.x()*width+dx*height/1080.),y=qRound((pt.y()+dy/1080.)*height);
            const auto [r,g,b]=pixel(x,y);
            bool yes=false;
            if(tier==0)yes=r>180&&g>158&&r>b+30&&g>b+22;
            else if(tier==1)yes=r>145&&b>154&&r>g+47&&b>g+45;
            else if(tier==2)yes=b>153&&g>123&&b>r+44&&g>r+40;
            else yes=g>147&&g>r+44&&g>b+43;
            if(yes)++matches;
        }
        if(matches>=18)return true;
    }
    return false;
}
inline QList<Cell> readBank(const Screen &s,const CardVisible &visible={}){
    QList<Cell> out;if(!isSelector(s))return out;
    static const QStringList labels{"黄金信物","精铸信物","漂流信物","斑驳信物"};
    for(int t=0;t<4;++t){
        auto head=unique(s,[&](const Word &w){return w.x()<.25&&w.text==labels[t];});
        if(!head)continue;
        const double y=head->y()+.101;
        if(y<.155||y>.885)continue;
        for(int c=0;c<(t==0?3:t==2?3:6);++c){
            const double x=.091+.093*c;
            const auto label=unique(s,[&](const Word &w){
                return std::abs(w.x()-x)<.035&&std::abs(w.y()-y-.064)<.022;
            });
            const auto remaining=unique(s,[&](const Word &w){
                return std::abs(w.x()-x-.024)<.024&&std::abs(w.y()-y-.03)<.019&&count(w.text).has_value();
            });
            const bool visual=visible&&visible(t,QPointF(x,y));
            if(!label&&!remaining&&!visual)continue;
            out<<Cell{t,c,label?label->text:QString{},QPointF(x,y),remaining?count(remaining->text):std::optional<int>{},visual};
        }
    }
    // The low-contrast green tier heading can drop out of full-frame OCR.
    // Recover only a row supported by multiple different named coin labels;
    // never infer coin identity from its position or a lone infinity glyph.
    if(std::none_of(out.cbegin(),out.cend(),[](const Cell &c){return c.tier==3&&!c.name.isEmpty();})){
        QList<Cell> coins;
        QSet<QString> names;QSet<int> columns;
        double row=-1.;
        for(const auto &w:s){
            if(w.x()<.06||w.x()>.59||w.y()<.23||w.y()>.87)continue;
            const auto label=normalized(w.text);
            const bool named=std::any_of(elements.cbegin(),elements.cend(),[&](const QString &el){
                return label.startsWith(el+"锈蚀")&&normalized(el+"锈蚀古币").startsWith(label);
            });
            if(!named)continue;
            const int col=qRound((w.x()-.091)/.093);
            const double x=.091+.093*col;
            if(col<0||col>=6||std::abs(w.x()-x)>.034||
               (row>=0&&std::abs(w.y()-row)>.019)||columns.contains(col)||names.contains(label)){
                coins.clear();break;
            }
            row=w.y();columns.insert(col);names.insert(label);
            const auto left=unique(s,[&](const Word &n){
                return std::abs(n.x()-x-.024)<.022&&std::abs(n.y()-w.y()+.034)<.02&&count(n.text).has_value();
            });
            const QPointF point{x,w.y()-.064};
            coins<<Cell{3,col,w.text,point,left?count(left->text):std::optional<int>{},visible&&visible(3,point)};
        }
        if(coins.size()>=3)out.append(coins);
    }
    return out;
}
inline std::optional<Cell> cellFor(const Token &t,const QList<Cell> &cells){
    std::optional<Cell> candidate;
    for(const auto &c:cells){
        if(c.tier!=t.tier)continue;
        const auto n=normalized(c.name),target=normalized(t.name);
        if(n.isEmpty()||target.isEmpty())continue;
        // A truncated prefix can open a preview only; carrying additionally
        // requires the full name in the independent heading on the right.
        if(n==target||(n.size()>=3&&tokenPreviewHint(c.name,t.name))){
            if(candidate)return {};
            candidate=c;
        }
    }
    return candidate;
}
inline QList<Cell> previewCells(const Token &token,const QList<Cell> &cells){
    QList<Cell> exact,prefix,tail;
    const auto name=normalized(token.name);
    if(name.isEmpty())return {};
    for(const auto &cell:cells){
        if(cell.tier!=token.tier||cell.at.y()<.19||cell.at.y()>.804)continue;
        const auto hint=normalized(cell.name);
        if(tokenTitleMatches(cell.name,token.name))exact<<cell;
        else if(tokenPreviewHint(cell.name,token.name))prefix<<cell;
        else if(cell.visual)tail<<cell;
    }
    return exact+prefix+tail;
}
inline bool recordReviewHeading(const Screen &s){
    return unique(s,[](const Word &w){
        return w.x()>.13&&w.x()<.40&&w.y()>.15&&w.y()<.33&&
            (w.text=="记录覆盖"||w.text=="紀錄覆蓋"||w.text=="纪录覆盖");
    }).has_value();
}
inline bool recordReviewVisible(const Screen &s){
    return recordReviewHeading(s)&&unique(s,[](const Word &w){
        return w.x()>.32&&w.x()<.68&&w.y()>.22&&w.y()<.37&&
            QRegularExpression("^(?:是否覆盖|是否覆蓋)[一-龥]{2,8}(?:的挑战记录|的挑戰記錄|的挑战纪录)[?？]?$")
                .match(w.text).hasMatch();
    });
}
inline const QString recordReviewHold=QStringLiteral("海墟纪录待确认");
struct RecordChange {int oldScore=0,newScore=0;QString landmark;QPointF confirm,cancel;};
inline bool floor11RecordNameAlias(int level,const QString &first,const QString &second){
    const auto canonical=[](const QString &name){return name=="海魇"||name=="海魘";};
    return level==11&&((first=="海魔"&&canonical(second))||(second=="海魔"&&canonical(first)));
}
inline bool recordBelongsToRun(const RecordChange &offer,int level,const QString &landmark,int total){
    if(total<=0||offer.newScore!=total||landmark.isEmpty())return false;
    if(offer.landmark==landmark)return true;
    // Only the observed floor-11 OCR substitution, and only for keeping
    // the old record. Never use a fuzzy floor name to authorize overwriting.
    return offer.newScore<=offer.oldScore&&floor11RecordNameAlias(level,landmark,offer.landmark);
}
inline bool matchingRecordOffer(const RecordChange &a,const RecordChange &b,int level){
    const auto agrees=[](const QPointF &x,const QPointF &y){
        return std::abs(x.x()-y.x())<=.021&&std::abs(x.y()-y.y())<=.021;
    };
    const bool sameLandmark=a.landmark==b.landmark||
        (a.newScore<=a.oldScore&&floor11RecordNameAlias(level,a.landmark,b.landmark));
    return a.oldScore==b.oldScore&&a.newScore==b.newScore&&sameLandmark&&
        agrees(a.confirm,b.confirm)&&agrees(a.cancel,b.cancel);
}
inline std::optional<RecordChange> recordOffer(const Screen &s){
    const auto labelled=[&](const QStringList &texts,double minX,double maxX,double minY,double maxY){
        return unique(s,[&](const Word &w){return w.x()>minX&&w.x()<maxX&&w.y()>minY&&w.y()<maxY&&texts.contains(w.text);});
    };
    const auto cancel=labelled({"取消"},.27,.43,.68,.79);
    if(!labelled({"记录覆盖"},.16,.43,.15,.25)||!labelled({"原纪录","原记录"},.27,.40,.30,.40)||
       !labelled({"新纪录","新记录"},.59,.72,.30,.40)||!cancel)return {};
    const auto prompt=unique(s,[](const Word &w){return w.x()>.32&&w.x()<.67&&w.y()>.23&&w.y()<.31&&
        QRegularExpression("^是否覆盖[一-龥]{2,8}的挑战记录[?]?$").match(w.text).hasMatch();});
    if(!prompt)return {};
    const auto choose=labelled({"确认","确定"},.55,.77,.68,.79);
    if(!choose)return {};
    static const QRegularExpression scoreText("^(?:SSS|SS|[SABCD])?([0-9]{1,6})$");
    const auto score=[&](double minX,double maxX){
        std::optional<int> value;
        for(const auto &w:s){
            if(w.x()<=minX||w.x()>=maxX||w.y()<=.59||w.y()>=.68)continue;
            const auto match=scoreText.match(clean(w.text));
            if(!match.hasMatch())continue;
            const int current=match.captured(1).toInt();
            if(value&&*value!=current)return std::optional<int>{};
            value=current;
        }
        return value;
    };
    const auto previous=score(.27,.43),next=score(.58,.73);
    if(!previous||!next)return {};
    auto name=QRegularExpression("^是否覆盖([一-龥]{2,8})的挑战记录[?]?$").match(prompt->text).captured(1);
    return RecordChange{*previous,*next,name,choose->at,cancel->at};
}
inline std::optional<RecordChange> recordImprovement(const Screen &s){
    const auto offer=recordOffer(s);
    return offer&&offer->newScore>offer->oldScore ? offer : std::nullopt;
}
inline int shownTotal(const Screen &s){
    const auto total=unique(s,[](const Word &w){return w.x()>.40&&w.x()<.60&&w.y()>.73&&w.y()<.85&&
        QRegularExpression("^[0-9]{1,6}$").match(w.text).hasMatch();});
    return total?total->text.toInt():-1;
}
inline std::optional<int> savedDetailScore(const Screen &s,const Landmark &landmark,int level){
    if(landmark.name.isEmpty()||!detail(s,landmark,level)||destructivePrompt(s)||seasonRecap(s))return {};
    static const QRegularExpression exact("^积分:([1-9][0-9]{0,7})$");
    const auto mark=unique(s,[&](const Word &w){return w.x()>.09&&w.x()<.30&&w.y()>.17&&w.y()<.32&&
        exact.match(clean(w.text)).hasMatch();});
    if(!mark)return {};
    return exact.match(clean(mark->text)).captured(1).toInt();
}
inline bool savedDetailIsS(const Screen &s,const Landmark &landmark,int level,int score){
    if(!savedDetailScore(s,landmark,level))return false;
    const auto mark=unique(s,[&](const Word &w){
        return w.x()>.09&&w.x()<.30&&w.y()>.17&&w.y()<.32&&clean(w.text)==QString("积分:%1").arg(score);
    });
    return mark&&reachesS(level,score,displayedRecordRank(s,mark->at));
}
inline bool recordedDetailScore(const Screen &s,const Landmark &landmark,int level,int score){
    const auto actual=savedDetailScore(s,landmark,level);
    return actual&&*actual==score;
}
enum class Result {None,Failed,NeedsConfirm,Settled};
inline std::optional<Word> scoreConfirm(const Screen &s){
    return unique(s,[](const Word &w){return w.x()>.35&&w.x()<.65&&w.y()>.81&&w.y()<.94&&
        (w.text=="确认成绩"||w.text=="確認成績");});
}
inline std::optional<Word> scoreReturn(const Screen &s){
    if(isDetail(s)||isSelector(s)||isMap(s)||destructivePrompt(s)||has(s,"退出确认")||
       (!has(s,"挑战结束")&&!has(s,"挑战成功")))return {};
    return unique(s,[](const Word &w){
        return w.x()>.24&&w.x()<.64&&w.y()>.80&&w.y()<.965&&
            (w.text=="返回海墟"||w.text=="返回海域");
    });
}
// Tie the visible total to the two independently labelled subtotal rows.
inline std::optional<int> settlementSubtotals(const Screen &s){
    int sum=0;
    for(int i=0;i<2;++i){
        const auto name=unique(s,[&](const Word &w){return w.text==halves[i]+"场";});
        if(!name)return {};
        const auto score=unique(s,[&](const Word &w){
            return w.x()>name->x()&&std::abs(w.y()-name->y())<.025&&
                QRegularExpression("^[0-9]{1,6}$").match(w.text).hasMatch();
        });
        if(!score)return {};
        sum+=score->text.toInt();
    }
    return sum;
}
inline std::optional<int> settlementConfirmedTotal(const Screen &s){
    if(isDetail(s)||isSelector(s)||isMap(s)||destructivePrompt(s)||has(s,"退出确认")||
       has(s,"挑战失败")||has(s,"时间耗尽")||
       (!has(s,"挑战成功")&&!has(s,"挑战结束"))||!scoreConfirm(s))return {};
    const auto sum=settlementSubtotals(s);
    if(!sum||!unique(s,[&](const Word &w){
        return w.x()>.40&&w.x()<.60&&w.y()>.73&&w.y()<.85&&w.text==QString::number(*sum);
    }))return {};
    return sum;
}
inline Result result(const Screen &s){
    if(isDetail(s)||isSelector(s)||isMap(s)||destructivePrompt(s)||has(s,"退出确认"))return Result::None;
    if(has(s,"挑战失败")||has(s,"时间耗尽"))return Result::Failed;
    if(!has(s,"挑战成功")&&!has(s,"挑战结束"))return Result::None;
    if(scoreReturn(s)&&(has(s,"挑战成功")||has(s,"新纪录")||settlementSubtotals(s)))return Result::Settled;
    return settlementConfirmedTotal(s)?Result::NeedsConfirm:Result::None;
}
struct SettledFloor {int level=0,total=0;};
// A result left behind after restart is actionable only when the screen
// identifies its floor independently, and the two subtotal rows sum to
// the shown total. The "continue" control is evidence, never a click target.
inline std::optional<SettledFloor> settledFloor(const Screen &s){
    if(result(s)!=Result::Settled||!scoreReturn(s))return {};
    const auto continueButton=unique(s,[](const Word &w){
        return w.x()>.53&&w.x()<.80&&w.y()>.83&&w.y()<.92&&w.text=="继续挑战";
    });
    if(!continueButton)return {};
    static const QRegularExpression nextRe(R"(^即将前往[一-龥]{2,8}[-—·]第([2-9]|1[01])层$)");
    const auto next=unique(s,[&](const Word &w){
        return std::abs(w.x()-continueButton->x())<.06&&w.y()>continueButton->y()&&
            w.y()<continueButton->y()+.10&&nextRe.match(w.text).hasMatch();
    });
    const auto total=shownTotal(s);
    if(!next||total<=0)return {};
    int sum=0;
    for(int i=0;i<2;++i){
        const auto row=unique(s,[&](const Word &w){
            return w.x()>.25&&w.x()<.42&&w.y()>(i?.46:.30)&&w.y()<(i?.62:.45)&&w.text==halves[i]+"场";
        });
        if(!row)return {};
        const auto number=unique(s,[&](const Word &w){
            return w.x()>.55&&w.x()<.75&&std::abs(w.y()-row->y())<.025&&
                w.text.contains(QRegularExpression("^[0-9]{1,6}$"));
        });
        if(!number)return {};
        sum+=number->text.toInt();
    }
    const auto level=nextRe.match(next->text).captured(1).toInt()-1;
    if(sum!=total||level<1||level>last)return {};
    return SettledFloor{level,total};
}
} // namespace okww::runtime::raid::sea
