#pragma once
#include <QPointF>
#include <optional>
#include <opencv2/imgproc.hpp>

namespace okww::runtime::raid::sea {
// Fallback for the nearby objective glyph after the distance text disappears.
// Never used before the upper score and the lower-portal objective are verified.
inline std::optional<QPointF> nearPortalMarker(const cv::Mat &image) {
    if (image.empty() || image.channels() != 3 || image.depth() != CV_8U) return {};
    static constexpr const char *sprite[] = {
        "....................................",
        "....................................",
        "....................................",
        "...............####.................",
        ".............########...............",
        "............##......##..............",
        "............#........#..............",
        "...........##........##.............",
        "...........#....#.....#.............",
        "...........#....##....#....##.......",
        "...........#....###...#.............",
        "........#..#....#######.............",
        ".......##..#.....######.............",
        "......###..#.......#####............",
        ".....####..##........#####..........",
        "....####....#.........#####.........",
        "...####.......#.........#####.......",
        "...####........#.........#####......",
        "...#####.........#.........####.....",
        ".....#####.................#####....",
        "......#####.........#......####.....",
        "........#####........##...####......",
        ".........######......##..####.......",
        "...........#####......#..##.........",
        "...........######.....#..#..........",
        "...........#..####....#.............",
        "...........#...###....#.............",
        "...........#.....#....#.............",
        "...........#.....#....#.............",
        "...........##........##.............",
        "............#........#..............",
        "............##......##..............",
        ".............########...............",
        "................##..................",
        "....................................",
        "....................................",
    };
    static const cv::Mat reference = [] {
        cv::Mat t(36,36,CV_8U);
        for (int y=0;y<t.rows;++y) for (int x=0;x<t.cols;++x)
            t.at<unsigned char>(y,x)=sprite[y][x]=='#'?255:0;
        return t;
    }();
    const double scale=image.rows/1080.;
    cv::Mat shape;
    cv::resize(reference,shape,{},scale,scale,cv::INTER_NEAREST);
    // Excludes the similarly-shaped HUD icon at the far left and the party skills.
    const cv::Rect area(int(image.cols*.155),int(image.rows*.13),
                        int(image.cols*.69),int(image.rows*.55));
    if (area.width<shape.cols || area.height<shape.rows) return {};
    const auto viewport=image(area);
    std::vector<cv::Mat> rgb;
    cv::split(viewport,rgb);
    cv::Mat lo,hi,spread,white,neutral,clean,scores;
    cv::min(rgb[0],rgb[1],lo);
    cv::min(lo,rgb[2],lo);
    cv::max(rgb[0],rgb[1],hi);
    cv::max(hi,rgb[2],hi);
    cv::subtract(hi,lo,spread);
    cv::compare(lo,199,white,cv::CMP_GT);
    cv::compare(spread,50,neutral,cv::CMP_LT);
    cv::bitwise_and(white,neutral,clean);
    cv::matchTemplate(clean,shape,scores,cv::TM_CCOEFF_NORMED);
    double best=0,runnerUp=0; cv::Point pixel;
    cv::minMaxLoc(scores,nullptr,&best,nullptr,&pixel);
    if (best<.68) return {};
    cv::Rect exclude(pixel.x-shape.cols,pixel.y-shape.rows,shape.cols*2+1,shape.rows*2+1);
    exclude &= cv::Rect(0,0,scores.cols,scores.rows);
    scores(exclude).setTo(-1);
    cv::minMaxLoc(scores,nullptr,&runnerUp);
    if (runnerUp>best-.11) return {};
    return QPointF((area.x+pixel.x+shape.cols*.5)/image.cols,
                   (area.y+pixel.y+shape.rows*.5)/image.rows);
}
} // namespace okww::runtime::raid::sea
