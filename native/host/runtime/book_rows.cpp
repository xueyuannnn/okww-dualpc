#include "book_rows.hpp"
#include "navigation.hpp"
#include "combat_vision.hpp"
#include <QSet>
#include <opencv2/imgproc.hpp>
namespace okww::runtime {
namespace {
constexpr double lastActionCenterX = .95;
bool thumbContinuesToBottom(const cv::Mat &frame, const QRect &thumb, int bottom, bool tacetTail) {
    const auto scale = frame.cols / 1920.;
    const int center = thumb.center().x();
    const int flank = std::max(2, qRound(6 * scale));
    const int resume = thumb.bottom() + 1;
    const int length = bottom - resume + 1;
    // On the Tacet list the overlay can cover more than half of the thumb.
    // A shorter bright segment is useful only if the full outline is still visible.
    const double minimumBrightHeight = tacetTail ? .05 : .07;
    if (center - flank < 0 || center + flank >= frame.cols || bottom >= frame.rows ||
        length <= 0 || length > frame.rows * .085 ||
        thumb.height() < frame.rows * minimumBrightHeight || thumb.width() > qRound(9 * scale) ||
        (tacetTail && bottom - thumb.top() + 1 < frame.rows * .12))
        return false;
    const auto lightness = [](const cv::Vec3b &pixel) {
        return (int(pixel[0]) + pixel[1] + pixel[2]) / 3;
    };
    int matches = 0;
    for (int y = resume; y <= bottom; ++y) {
        const auto *row = frame.ptr<cv::Vec3b>(y);
        const auto &pixel = row[center];
        const auto [low, high] = std::minmax({pixel[0], pixel[1], pixel[2]});
        const bool continues = low >= 115 && high - low <= 28 &&
            lightness(pixel) >= std::min(lightness(row[center - flank]), lightness(row[center + flank])) + 13;
        if (continues)
            ++matches;
        else if (y == bottom)
            return false;
    }
    return matches >= length * .90;
}
bool hasBookButtonBackground(const cv::Mat &gray, double y) {
    const auto button = gameBox(gray, .875, y - .006, .935, y + .006);
    cv::Mat dark;
    cv::threshold(gray(cv::Rect(button.x(), button.y(), button.width(), button.height())),
                  dark, 80, 255, cv::THRESH_BINARY_INV);
    if (cv::countNonZero(dark) < dark.total() * .20) return false;
    // The region header can match the button edge, but the card immediately
    // left of the action controls is bright. Avoid the map icon and the button label.
    const auto card = gameBox(gray, .826, y - .015, .841, y + .015);
    return cv::mean(gray(cv::Rect(card.x(), card.y(), card.width(), card.height())))[0] >= 120;
}
bool isBookTitle(const QString &text) {
    static const QRegularExpression letters("\\p{L}");
    static const QRegularExpression controls(
        "索拉等级|索拉等級|查看各等级|查看各等級|本周剩余|本週剩餘|SOL3\\s*Phase|preview\\s*rewards",
        QRegularExpression::CaseInsensitiveOption);
    return letters.match(text).hasMatch() && !controls.match(text).hasMatch();
}
}
QVector<BookRow> readBookRows(TaskContext &c) {
    const auto area=gameBox(c.frame,.82,.205,.97,.88);
    auto buttons=c.templates.find(c.frame,"boss_proceed",{.threshold=.76,.search=area,.limit=0});
    if(c.streamedImage() || c.nativeRgbImage()) {
        buttons+=c.templates.find(c.frame,"boss_proceed",{.threshold=.72,.search=area,.grayscale=true,.limit=0,.blurSigma=.55});
    }
    cv::Mat grayFrame;
    if (!buttons.isEmpty()) cv::cvtColor(c.frame, grayFrame, cv::COLOR_BGR2GRAY);
    buttons.erase(std::remove_if(buttons.begin(),buttons.end(),[&](const auto &button){
        // The right edge of a group header/dropdown resembles the button
        // template, but it is outside the action-button column.
        if (button.center().x() >= c.frame.cols * lastActionCenterX) return true;
        return !hasBookButtonBackground(grayFrame, button.center().y() / c.frame.rows);
    }),buttons.end());
    const auto text=c.text(.39,.18,.97,.88,.65);
    for(const auto &line:text) {
        if(line.center().x()<c.frame.cols*.84 || line.center().x()>=c.frame.cols*lastActionCenterX || !QRegularExpression(
            "^(?:前往|传送|傳送|直接挑[战戰]|Proceed|Go\\s*to|Teleport|(?:Direct\\s*)?Challenge|Challenge\\s*Directly)$",
            QRegularExpression::CaseInsensitiveOption).match(line.text.trimmed()).hasMatch())continue;
        buttons.append({"boss_proceed",line.box,line.confidence});
    }
    std::sort(buttons.begin(),buttons.end(),[](const auto &a,const auto &b){return a.confidence>b.confidence;});
    QVector<Match> unique;
    for(const auto &button:buttons) {
        if(std::none_of(unique.begin(),unique.end(),[&](const auto &other){
            return std::abs(other.center().y()-button.center().y())<c.frame.rows*.018;
        }))unique.append(button);
    }
    std::sort(unique.begin(),unique.end(),[](const auto &a,const auto &b){return a.center().y()<b.center().y();});
    QVector<BookRow> rows;
    for(const auto &button:unique) {
        const double y=button.center().y()/c.frame.rows;
        // Anchor identity to the card portrait and title, excluding reward
        // thumbnails and the fixed selector above the list.
        const auto region=gameBox(c.frame,.40,std::max(.205,y-.085),.622,std::min(.88,y+.025));
        cv::Mat gray,small;
        cv::cvtColor(c.frame(cv::Rect(region.x(),region.y(),region.width(),region.height())),gray,cv::COLOR_BGR2GRAY);
        cv::resize(gray,small,{192,48},0,0,cv::INTER_AREA);
        cv::GaussianBlur(small,small,{3,3},.55);
        QStringList names;
        for(const auto &line:text) {
            if(region.contains(line.center().toPoint()) && line.center().y()<button.center().y() &&
               isBookTitle(line.text))
                names.append(normalizeNavigationText(line.text));
        }
        rows.append({button,small,names.join('|')});
    }
    return rows;
}
double bookRowVisualSimilarity(const BookRow &a,const BookRow &b) {
    if(a.identity.empty() || b.identity.empty())return 0.;
    cv::Scalar mean, deviation;
    cv::meanStdDev(a.identity,mean,deviation);
    if(deviation[0]<3.)return 0.;
    cv::Mat search,scores;
    cv::copyMakeBorder(b.identity,search,2,2,3,3,cv::BORDER_REPLICATE);
    cv::matchTemplate(search,a.identity,scores,cv::TM_CCOEFF_NORMED);
    double score=0;cv::minMaxLoc(scores,nullptr,&score);
    return std::isfinite(score) ? score : 0.;
}
double bookRowSimilarity(const BookRow &a,const BookRow &b,bool stationary) {
    if(!a.title.isEmpty() && a.title.size()>=3 && a.title==b.title)return 1.;
    const double visual=bookRowVisualSimilarity(a,b);
    // Only a no-input observation may disregard conflicting OCR. After scrolling,
    // adjacent entries can share almost the same artwork and reward description.
    if(stationary && visual>=.90)return visual;
    if(!a.title.isEmpty() && !b.title.isEmpty()) {
        const auto tokens=[](const QString &title) {
            QStringList result;
            for(auto part:title.split('|',Qt::SkipEmptyParts)) {
                part=normalizeNavigationText(part);
                part.remove(QRegularExpression("[^\\p{L}\\p{N}]"));
                if(!part.isEmpty() && !result.contains(part))result.append(part);
            }
            return result;
        };
        const auto similarPart=[](const QString &p,const QString &q) {
            if(p==q)return true;
            const int n=int(p.size()),m=int(q.size());
            if(n<4 || m<4)return false;
            std::vector<int> dp(size_t(m+1),0);
            for(int i=1;i<=n;++i) {
                int prev=0;
                for(int j=1;j<=m;++j) {
                    const int cur=dp[size_t(j)];
                    dp[size_t(j)]=(p[i-1]==q[j-1])?(prev+1):std::max(dp[size_t(j)],dp[size_t(j-1)]);
                    prev=cur;
                }
            }
            return dp[size_t(m)]*4>=3*std::max(n,m);
        };
        const auto left=tokens(a.title),right=tokens(b.title);
        const auto allMatched=[&](const QStringList &src,const QStringList &dst) {
            return std::all_of(src.begin(),src.end(),[&](const QString &p) {
                return std::any_of(dst.begin(),dst.end(),[&](const QString &q) { return similarPart(p,q); });
            });
        };
        bool anchor=false;
        for(const auto &p:left)
            if(p.size()>=3 && std::any_of(right.begin(),right.end(),[&](const QString &q) { return similarPart(p,q); }))
                anchor=true;
        // Missing OCR lines or changed reading order are not conflicting names.
        // Two different nonempty names still veto a visual lookalike.
        if(!anchor || !(allMatched(left,right) || allMatched(right,left)))return 0.;
        return visual>=.86 ? visual : 0.;
    }
    return visual;
}
int bookListBoundary(TaskContext &c, bool bottom, bool tacetTail) {
    const auto bars=colorRectangles(c.frame,{{190,190,190},{255,255,255}},
        std::max(1.,c.frame.cols*3./2560),std::max(3.,c.frame.rows*8./1440),-1,
        gameBox(c.frame,.968,.188,.980,.884),.75);
    if (bars.empty()) return -1;
    const auto thumb = std::max_element(bars.begin(), bars.end(), [](const auto &a, const auto &b) {
        return a.box.height() < b.box.height();
    });
    if (bottom) {
        const auto end = int(std::ceil(c.frame.rows * (tacetTail ? .877 : .864)));
        // A streaming statistics overlay can dim the end of the thumb without
        // hiding its continuous narrow outline.
        return thumb->box.bottom() >= end ||
            (c.streamedImage() && thumbContinuesToBottom(c.frame, thumb->box, end, tacetTail));
    }
    // Some categories start below the World Level selector, near 25% of the
    // screen. Accept that top only when the fixed selector is visible.
    const bool loweredList = thumb->box.height() >= c.frame.rows * .12 &&
        matchingText(c.text(.37, .185, .96, .248, .65),
                     "索拉等[级級]|各等[级級][奖獎][励勵]|SOL3\\s*Phase|preview\\s*rewards").has_value();
    const auto thumbTop = thumb->box.y();
    if (thumbTop <= c.frame.rows * (loweredList ? .261 : .211)) return 1;
    if (thumbTop > c.frame.rows * .29) return 0;
    // Filters occupy different heights in the guide. The thumb starts below
    // the fixed label and moves away from it as the list scrolls.
    const auto filter = matchingText(c.text(.365, .135, .61, .28, .65),
        "^(?:合[鸣鳴]套[装裝]|武器[类類]型)[筛篩][选選]$");
    if (!filter) return 0;
    const auto gap = thumbTop - filter->box.bottom();
    return gap >= 0 && gap <= c.frame.rows * .036;
}
} // namespace okww::runtime
