#include "opencv_geometry.hpp"
#include "combat_vision.hpp"
#include "gauge_analysis.hpp"
#include "vision_abi.hpp"
#include <opencv2/imgproc.hpp>
namespace okww::runtime {
namespace {
struct CombatColors {
    ColorRange normalHealth, bossHealth;
    bool expandGoldRim;
};
const CombatColors standardColors{{{55, 55, 174}, {76, 85, 225}}, {{4, 30, 245}, {75, 185, 255}}, true};
const CombatColors nativeRgbColors{{{55, 55, 174}, {76, 85, 225}}, {{4, 30, 245}, {75, 185, 255}}, false};

TargetRingEvidence targetRingObservation(const cv::Mat &image, const cv::Mat &reference, bool foregroundGold,
                                         bool expandGoldRim) {
    if(image.empty() || reference.empty() || image.size()!=reference.size() ||
       image.type()!=CV_8UC3 || reference.type()!=CV_8UC3)return {};
    cv::Mat expected, observed, ring, gold, innerRim, outerRim, neutral, control, corners;
    cv::cvtColor(reference,expected,cv::COLOR_BGR2HSV);
    cv::cvtColor(image,observed,cv::COLOR_BGR2HSV);
    cv::inRange(expected,cv::Scalar(12,65,55),cv::Scalar(45,255,255),ring);
    cv::inRange(observed,cv::Scalar(10,35,55),cv::Scalar(48,255,255),gold);
    cv::dilate(ring,innerRim,cv::Mat::ones(3,3,CV_8U));
    cv::dilate(ring,outerRim,cv::Mat::ones(5,5,CV_8U));
    cv::inRange(expected,cv::Scalar(0,0,0),cv::Scalar(179,120,200),neutral);
    // A scene-wide gold tint reaches the surrounding pixels as well as the rim.
    control=outerRim & ~innerRim & neutral;
    corners=cv::Mat::zeros(ring.size(),CV_8U);
    const int w=std::max(1,qRound(image.cols*.2)),h=std::max(1,qRound(image.rows*.2));
    for(const auto &p:{cv::Point(0,0),cv::Point(image.cols-w,0),
                       cv::Point(0,image.rows-h),cv::Point(image.cols-w,image.rows-h)})
        corners(cv::Rect(p.x,p.y,w,h)).setTo(255);
    corners &= neutral;
    const int ringPixels=cv::countNonZero(ring), controlPixels=cv::countNonZero(control);
    if(ringPixels<4 || controlPixels<4)return {};
    const int cornerPixels=cv::countNonZero(corners);
    const auto evidence=[&](const cv::Mat &mask) -> TargetRingEvidence {
        const double background=std::max(double(cv::countNonZero(mask & control))/controlPixels,
            cornerPixels>=4 ? double(cv::countNonZero(mask & corners))/cornerPixels : 0.);
        return {double(cv::countNonZero(mask & ring))/ringPixels,background};
    };
    auto result=evidence(gold);
    // On a yellow scene, the loose hue mask also paints the empty rim gold.
    // Compare the more saturated foreground against the same local controls;
    // keep the original tolerance when the background is not gold-heavy.
    if(foregroundGold && result.background>=.5) {
        cv::inRange(observed,cv::Scalar(10,90,55),cv::Scalar(48,255,255),gold);
        result=evidence(gold);
    }
    if(foregroundGold && expandGoldRim) {
        // Small rims lose colored pixels after chroma subsampling or scaling.
        // Expand the observed mask, then compare both rim and background again.
        cv::dilate(gold,gold,cv::Mat::ones(3,3,CV_8U));
        result=evidence(gold);
    }
    return result;
}
}
TargetRingEvidence targetRingEvidence(const cv::Mat &image, const cv::Mat &reference) {
    return targetRingObservation(image,reference,false,false);
}
bool systemRunDialogConfirmed(const QVector<TextLine> &lines) {
    return rust::visionRun(
               rust::VisionMethod::RunDialog, {}, [&](rust::VisionOp op, const double *a, double *out) {
                   switch (op) {
                   case rust::VisionOp::RunAnchor: {
                       const QStringList patterns{"Windows.*(名称|名稱|name)|Type.*name.*program",
                                                  "^(打开|開啟|Open)\\s*[(（:]", "浏览|瀏覽|Browse"};
                       out[0] = bool(matchingText(lines, patterns.at(int(a[0]))));
                       break;
                   }
                   default:
                       fail("Rust RunDialog 识别宿主操作无效");
                   }
               })[0] != 0;
}
static bool enemyLevelConfirmed(const QVector<TextLine> &lines) {
    return rust::visionRun(
               rust::VisionMethod::LevelConfirmed, {}, [&](rust::VisionOp op, const double *a, double *out) {
                   switch (op) {
                   case rust::VisionOp::FullLevel: {
                       out[0] = bool(matchingText(lines, "(?<![A-Za-z])Lv[\\s.·]*\\d{1,3}(?!\\d)"));
                       break;
                   }
                   case rust::VisionOp::TextCount: {
                       out[0] = double(lines.size());
                       break;
                   }
                   case rust::VisionOp::LevelPrefix: {
                       out[0] = QRegularExpression("^Lv[\\s.·]*$", QRegularExpression::CaseInsensitiveOption)
                                    .match(lines.at(int(a[0])).text.trimmed())
                                    .hasMatch();
                       break;
                   }
                   case rust::VisionOp::LevelNumber: {
                       out[0] = QRegularExpression("^\\d{1,3}$")
                                    .match(lines.at(int(a[0])).text.trimmed())
                                    .hasMatch();
                       break;
                   }
                   case rust::VisionOp::LevelGeometry: {
                       const auto &prefix = lines.at(int(a[0]));
                       const auto &number = lines.at(int(a[1]));
                       out[0] = std::max(prefix.box.height(), number.box.height());
                       out[1] = number.box.left() - prefix.box.right();
                       out[2] = number.center().y() - prefix.center().y();
                       break;
                   }
                   default:
                       fail("Rust LevelConfirmed 识别宿主操作无效");
                   }
               })[0] != 0;
}
int segmentedGaugeValue(const cv::Mat &image, ColorRange color, int segments, int minFrequency,
                        int maxFrequency, double minAmplitude) {
    if (minFrequency == 0 && maxFrequency == 0) {
        if (image.empty() || segments <= 0) return 0;
        cv::Mat middle(1, 1, CV_8UC3,
                       cv::Scalar((int(color.lower[0]) + int(color.upper[0])) / 2,
                                  (int(color.lower[1]) + int(color.upper[1])) / 2,
                                  (int(color.lower[2]) + int(color.upper[2])) / 2));
        cv::cvtColor(middle, middle, cv::COLOR_BGR2HSV);
        const auto ref = middle.at<cv::Vec3b>(0, 0);
        const int refH = ref[0];
        const int minS = std::max(20, ref[1] / 2);
        const int minV = std::max(40, ref[2] / 2);
        cv::Mat bgr = image.channels() == 4 ? cv::Mat() : image;
        if (image.channels() == 4) cv::cvtColor(image, bgr, cv::COLOR_BGRA2BGR);
        cv::Mat hsv;
        cv::cvtColor(bgr, hsv, cv::COLOR_BGR2HSV);
        cv::Mat mask(hsv.rows, hsv.cols, CV_8UC1, cv::Scalar(0));
        for (int y = 0; y < hsv.rows; ++y) {
            const auto *hrow = hsv.ptr<cv::Vec3b>(y);
            auto *mrow = mask.ptr<uchar>(y);
            for (int x = 0; x < hsv.cols; ++x) {
                const int d = std::abs(int(hrow[x][0]) - refH);
                const int hueDist = std::min(d, 180 - d);
                if (hueDist <= 35 && hrow[x][1] >= minS && hrow[x][2] >= minV) {
                    mrow[x] = 255;
                }
            }
        }
        const int step = std::max(1, mask.cols / segments);
        int forte = 0;
        for (int index = 0; index < segments; ++index) {
            const int x0 = step * index;
            const int w = std::min(step, mask.cols - x0);
            if (w <= 0) break;
            if (cv::mean(mask(cv::Rect(x0, 0, w, mask.rows)))[0] / 255.0 >= minAmplitude) {
                forte = index + 1;
            } else {
                break;
            }
        }
        return forte;
    }
    cv::Mat mask;
    const std::array args{double(segments), double(minFrequency), double(maxFrequency), minAmplitude};
    return int(rust::visionRun(
        rust::VisionMethod::SegmentedGauge, args, [&](rust::VisionOp op, const double *a, double *out) {
            switch (op) {
            case rust::VisionOp::ImageEmpty: {
                out[0] = image.empty();
                break;
            }
            case rust::VisionOp::MakeGaugeMask: {
                cv::inRange(image, color.lower, color.upper, mask);
                break;
            }
            case rust::VisionOp::AnalyzeGauge: {
                out[0] = nativeSegmentedGaugeMask(mask, int(a[0]), int(a[1]), int(a[2]), a[3]);
                break;
            }
            default:
                fail("Rust SegmentedGauge 识别宿主操作无效");
            }
        })[0]);
}
QVector<Match> colorRectangles(const cv::Mat &frame, ColorRange color, double minWidth, double minHeight,
                               double maxHeight, std::optional<QRect> area, double minimumFill) {
    QRect r;
    cv::Mat mask;
    cv::Rect b;
    std::vector<std::vector<cv::Point>> contours;
    QVector<Match> results;
    const std::array args{minWidth, minHeight, maxHeight, minimumFill};
    rust::visionRun(rust::VisionMethod::Rectangles, args,
                    [&](rust::VisionOp op, const double *a, double *out) {
                        switch (op) {
                        case rust::VisionOp::IntersectColorArea: {
                            r = area.value_or(QRect(0, 0, frame.cols, frame.rows))
                                    .intersected({0, 0, frame.cols, frame.rows});
                            break;
                        }
                        case rust::VisionOp::ColorAreaEmpty: {
                            out[0] = r.isEmpty();
                            break;
                        }
                        case rust::VisionOp::MakeColorContours: {
                            cv::inRange(frame(cv::Rect(r.x(), r.y(), r.width(), r.height())), color.lower,
                                        color.upper, mask);
                            cv::findContours(mask, contours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);
                            break;
                        }
                        case rust::VisionOp::ContourCount: {
                            out[0] = double(contours.size());
                            break;
                        }
                        case rust::VisionOp::SelectContour: {
                            b = cv::boundingRect(contours.at(size_t(a[0])));
                            break;
                        }
                        case rust::VisionOp::ContourBounds: {
                            out[0] = b.width;
                            out[1] = b.height;
                            out[2] = b.y;
                            break;
                        }
                        case rust::VisionOp::ContourFill: {
                            out[0] = double(cv::countNonZero(mask(b))) / b.area();
                            break;
                        }
                        case rust::VisionOp::AppendColorRect: {
                            results.append({"health", {r.x() + b.x, r.y() + b.y, b.width, b.height}, a[0]});
                            break;
                        }
                        default:
                            fail("Rust Rectangles 识别宿主操作无效");
                        }
                    });
    return results;
}
QVector<Match> shiftedBarCandidates(const cv::Mat &frame) {
    cv::Mat hsv, kernel, mask;
    cv::Rect b, core;
    std::vector<std::vector<cv::Point>> contours;
    QVector<Match> boxes, unique;
    rust::visionRun(
        rust::VisionMethod::ShiftedCandidates, {}, [&](rust::VisionOp op, const double *a, double *out) {
            switch (op) {
            case rust::VisionOp::ImageSize: {
                out[0] = frame.cols;
                out[1] = frame.rows;
                break;
            }
            case rust::VisionOp::PixelRound: {
                out[0] = pixelRound(a[0]);
                break;
            }
            case rust::VisionOp::PrepareShifted: {
                cv::cvtColor(frame, hsv, cv::COLOR_BGR2HSV);
                kernel = cv::Mat::ones(1, int(a[0]), CV_8U);
                break;
            }
            case rust::VisionOp::ShiftedContours: {
                cv::Mat upper, joined, horizontal;
                cv::inRange(hsv, cv::Scalar(0, 55, a[0]), cv::Scalar(26, 255, 255), mask);
                cv::inRange(hsv, cv::Scalar(170, 55, a[0]), cv::Scalar(179, 255, 255), upper);
                mask |= upper;
                cv::morphologyEx(mask, joined, cv::MORPH_CLOSE, kernel);
                cv::findContours(joined, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
                cv::morphologyEx(mask, horizontal, cv::MORPH_OPEN, cv::Mat::ones(1, int(a[1]), CV_8U));
                std::vector<std::vector<cv::Point>> isolated;
                cv::findContours(horizontal, isolated, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
                contours.insert(contours.end(), isolated.begin(), isolated.end());
                break;
            }
            case rust::VisionOp::ContourCount: {
                out[0] = double(contours.size());
                break;
            }
            case rust::VisionOp::SelectContour: {
                b = cv::boundingRect(contours.at(size_t(a[0])));
                break;
            }
            case rust::VisionOp::ContourBounds: {
                out[0] = b.width;
                out[1] = b.height;
                out[2] = b.y;
                break;
            }
            case rust::VisionOp::ContourFill: {
                out[0] = double(cv::countNonZero(mask(b))) / b.area();
                break;
            }
            case rust::VisionOp::SelectContourCore: {
                core = a[0] != 0 ? cv::Rect(b.x + 1, b.y + 1, b.width - 2, b.height - 2) : b;
                break;
            }
            case rust::VisionOp::CoreFill: {
                out[0] = double(cv::countNonZero(mask(core))) / core.area();
                break;
            }
            case rust::VisionOp::AppendShiftedRect: {
                boxes.append({"shifted_health", {b.x, b.y, b.width, b.height}, a[0]});
                break;
            }
            case rust::VisionOp::CandidateCount: {
                out[0] = double(boxes.size());
                break;
            }
            case rust::VisionOp::BarConfidence: {
                out[0] = boxes.at(int(a[0])).confidence;
                break;
            }
            case rust::VisionOp::AllocationFailure: {
                throw std::bad_alloc();
                break;
            }
            case rust::VisionOp::CandidateOverlap: {
                const auto &box = boxes.at(int(a[0]));
                const auto &other = boxes.at(int(a[1]));
                const auto intersection = box.box.intersected(other.box);
                out[0] = double(intersection.width()) * intersection.height() /
                         std::min(box.box.width() * box.box.height(), other.box.width() * other.box.height());
                break;
            }
            case rust::VisionOp::AppendUnique: {
                unique.append(boxes.at(int(a[0])));
                break;
            }
            default:
                fail("Rust ShiftedCandidates 识别宿主操作无效");
            }
        });
    return unique;
}
CombatVision::CombatVision(TaskContext &context, const QString &catalog) : context_(context) {
    QJsonArray entries, templates;
    QJsonObject entry;
    CharacterDefinition definition;
    rust::visionRun(rust::VisionMethod::Initialize, {}, [&](rust::VisionOp op, const double *a, double *out) {
        switch (op) {
        case rust::VisionOp::CharacterEntries: {
            entries = readJson(catalog)["characters"].toArray();
            out[0] = double(entries.size());
            break;
        }
        case rust::VisionOp::SelectEntry: {
            entry = entries.at(int(a[0])).toObject();
            definition = {};
            break;
        }
        case rust::VisionOp::InitializeDefinition: {
            definition.className = entry["class"].toString();
            definition.canonical = entry["canonical"].toString();
            definition.role = Role(entry["role"].toInt());
            definition.element = entry["element"].toInt(-1);
            definition.buffTime = entry["buff_time"].toDouble();
            definition.shortTarget = entry["target_box_short_combat_check"].toBool();
            break;
        }
        case rust::VisionOp::TemplateEntries: {
            templates = entry["templates"].toArray();
            out[0] = double(templates.size());
            break;
        }
        case rust::VisionOp::AppendTemplate: {
            definition.templates.append(templates.at(int(a[0])).toString());
            break;
        }
        case rust::VisionOp::TemplatesEmpty: {
            out[0] = definition.templates.isEmpty();
            break;
        }
        case rust::VisionOp::ClassNameEmpty: {
            out[0] = definition.className.isEmpty();
            break;
        }
        case rust::VisionOp::Throw: {
            fail("角色模板目录无效");
            break;
        }
        case rust::VisionOp::AppendDefinition: {
            definitions_.append(std::move(definition));
            break;
        }
        default:
            fail("Rust Initialize 识别宿主操作无效");
        }
    });
}
void CombatVision::reset() {
    rust::visionRun(rust::VisionMethod::Reset, {}, [&](rust::VisionOp op, const double *a, double *out) {
        switch (op) {
        case rust::VisionOp::ClearCooldowns: {
            cooldowns_.clear();
            break;
        }
        case rust::VisionOp::ResetPartyVersion: {
            partyVersion_ = UINT64_MAX;
            break;
        }
        case rust::VisionOp::ResetCooldownVersion: {
            cdVersion_ = UINT64_MAX;
            break;
        }
        default:
            fail("Rust Reset 识别宿主操作无效");
        }
    });
}
PartyHud CombatVision::party() {
    const auto result =
        rust::visionRun(rust::VisionMethod::Party, {}, [&](rust::VisionOp op, const double *a, double *out) {
            switch (op) {
            case rust::VisionOp::PartyVersionMatches: {
                out[0] = partyVersion_ == context_.frameVersion;
                break;
            }
            case rust::VisionOp::ReadParty: {
                party_ = context_.party();
                break;
            }
            case rust::VisionOp::StorePartyVersion: {
                partyVersion_ = context_.frameVersion;
                break;
            }
            case rust::VisionOp::PartyData: {
                out[0] = party_.visible;
                out[1] = party_.current;
                out[2] = party_.size;
                break;
            }
            default:
                fail("Rust Party 识别宿主操作无效");
            }
        });
    return {result[0] != 0, int(result[1]), int(result[2])};
}
QRect CombatVision::box(const QString &name) {
    return context_.templates.box(name, {context_.frame.cols, context_.frame.rows});
}
bool CombatVision::downedMember(int index, const QString &portrait, bool highDifficulty, bool failedSwitch) {
    const auto hud = party();
    const auto &frame = context_.frame;
    if (!hud.visible || hud.current < 0 || index < 0 || index >= hud.size || index == hud.current ||
        frame.type() != CV_8UC3 || !context_.templates.contains(portrait))
        return false;

    const auto area = box(QString("box_char_%1").arg(index + 1));
    const auto scaled = [&](double value) { return qRound(value * frame.rows / 1080.); };
    const QRect face(area.left() + qRound(.20 * area.width()), area.top() + scaled(15),
                     qRound(.74 * area.width()), scaled(48));
    const QRect health(area.left() - scaled(2), area.top() + scaled(79), scaled(78),
                       std::max(2, scaled(3)));
    const QRect bounds(0, 0, frame.cols, frame.rows);
    if (face.isEmpty() || health.isEmpty() || !bounds.contains(face) || !bounds.contains(health))
        return false;

    const auto neutralRatio = [](const cv::Mat &image, int chroma, int brightness) {
        int neutral = 0;
        for (int y = 0; y < image.rows; ++y) {
            const auto *row = image.ptr<cv::Vec3b>(y);
            for (int x = 0; x < image.cols; ++x) {
                const auto &[low, high] = std::minmax({row[x][0], row[x][1], row[x][2]});
                neutral += high - low <= chroma && high <= brightness;
            }
        }
        return double(neutral) / double(image.total());
    };
    const auto avatar=frame(cv::Rect(face.x(),face.y(),face.width(),face.height()));
    const auto hp=frame(cv::Rect(health.x(),health.y(),health.width(),health.height()));
    if (neutralRatio(avatar, highDifficulty ? 20 : 14, 255) < (highDifficulty ? .92 : .90))
        return false;
    bool empty = neutralRatio(hp, highDifficulty ? 26 : 17,
                              highDifficulty ? 135 : 120) >= (highDifficulty ? .91 : .98);
    if (!empty && highDifficulty && failedSwitch) {
        // The disabled HP line may sit a few pixels above the legacy box.
        // Inspect its center only, and only after stable rejected switches.
        for(int offset : {72,75,78}) {
            const QRect line(area.left()+scaled(10),area.top()+scaled(offset),
                             scaled(52),std::max(1,scaled(1)));
            if(!line.isEmpty() && bounds.contains(line) &&
               neutralRatio(frame(cv::Rect(line.x(),line.y(),line.width(),line.height())),42,140)>=.94) {
                empty=true; break;
            }
        }
    }
    if (!empty) return false;

    // Naturally monochrome character portraits cannot confirm loss of colour.
    const auto reference = context_.templates.pattern(portrait, {frame.cols, frame.rows});
    return !reference.empty() && reference.type() == CV_8UC3 &&
           ((highDifficulty && failedSwitch) || neutralRatio(reference, 24, 255) < .60);
}
std::optional<Match> CombatVision::best(QRect area, QStringList names, double threshold) {
    std::optional<Match> result, match;
    const std::array args{threshold};
    rust::visionRun(rust::VisionMethod::Best, args, [&](rust::VisionOp op, const double *a, double *out) {
        switch (op) {
        case rust::VisionOp::MatchNamesCount: {
            out[0] = double(names.size());
            break;
        }
        case rust::VisionOp::FindMatch: {
            match = context_.find(names.at(int(a[0])), {.threshold = a[1], .search = area});
            out[0] = match.has_value();
            break;
        }
        case rust::VisionOp::ResultExists: {
            out[0] = result.has_value();
            break;
        }
        case rust::VisionOp::CandidateConfidence: {
            out[0] = match->confidence;
            break;
        }
        case rust::VisionOp::ResultConfidence: {
            out[0] = result->confidence;
            break;
        }
        case rust::VisionOp::StoreMatch: {
            result = match;
            break;
        }
        default:
            fail("Rust Best 识别宿主操作无效");
        }
    });
    return result;
}
std::optional<CharacterIdentity> CombatVision::character(int index, const CharacterState *previous) {
    QRect area;
    const CharacterDefinition *definition = nullptr;
    std::optional<Match> match;
    std::optional<CharacterIdentity> result, softened;
    const std::array args{double(index)};
    rust::visionRun(
        rust::VisionMethod::Character, args, [&](rust::VisionOp op, const double *a, double *out) {
            switch (op) {
            case rust::VisionOp::Throw: {
                fail("角色位置无效");
                break;
            }
            case rust::VisionOp::CharacterArea: {
                area = box(QString("box_char_%1").arg(int(a[0]) + 1));
                break;
            }
            case rust::VisionOp::PreviousExists: {
                out[0] = previous != nullptr;
                break;
            }
            case rust::VisionOp::PreviousConfidence: {
                out[0] = previous->confidence;
                break;
            }
            case rust::VisionOp::DefinitionsCount: {
                out[0] = double(definitions_.size());
                break;
            }
            case rust::VisionOp::SelectDefinition: {
                definition = &definitions_.at(int(a[0]));
                break;
            }
            case rust::VisionOp::DefinitionHasPrevious: {
                out[0] = definition->templates.contains(previous->name);
                break;
            }
            case rust::VisionOp::FindDefinitionBest: {
                match = best(area, definition->templates, a[0]);
                out[0] = match.has_value();
                break;
            }
            case rust::VisionOp::BuildResultIdentity: {
                result = CharacterIdentity{*definition, match->confidence};
                break;
            }
            case rust::VisionOp::ResultIdentityExists: {
                out[0] = result.has_value();
                break;
            }
            case rust::VisionOp::CandidateConfidence: {
                out[0] = match->confidence;
                break;
            }
            case rust::VisionOp::IdentityConfidence: {
                out[0] = result->confidence;
                break;
            }
            case rust::VisionOp::TemplateCount: {
                out[0] = double(definition->templates.size());
                break;
            }
            case rust::VisionOp::FindSoftTemplate: {
                match =
                    context_.find(definition->templates.at(int(a[0])),
                                  {.threshold = a[1], .search = area, .grayscale = true, .blurSigma = a[2]});
                out[0] = match.has_value();
                break;
            }
            case rust::VisionOp::SoftConfidence: {
                out[0] = match->confidence;
                break;
            }
            case rust::VisionOp::SoftResultExists: {
                out[0] = softened.has_value();
                break;
            }
            case rust::VisionOp::SoftResultConfidence: {
                out[0] = softened->confidence;
                break;
            }
            case rust::VisionOp::StoreSoftIdentity: {
                softened = CharacterIdentity{*definition, a[0]};
                break;
            }
            case rust::VisionOp::AdoptSoftIdentity: {
                result = softened;
                break;
            }
            default:
                fail("Rust Character 识别宿主操作无效");
            }
        });
    return result;
}
double CombatVision::cdX(int width, int height, double x) {
    const std::array args{double(width), double(height), x};
    return rust::visionRun(rust::VisionMethod::CdX, args,
                           [&](rust::VisionOp op, const double *a, double *out) {
                               switch (op) {
                               default:
                                   fail("Rust CdX 识别宿主操作无效");
                               }
                           })[0];
}
void CombatVision::refreshCooldowns(int index) {
    Cooldowns cds;
    QRect area;
    QVector<TextLine> lines;
    QRegularExpressionMatch match;
    const QRegularExpression regex("^\\s*(\\d{1,2})(?:[.,·]\\s*(\\d))?\\s*$");
    const std::array args{double(index)};
    rust::visionRun(rust::VisionMethod::RefreshCooldowns, args,
                    [&](rust::VisionOp op, const double *a, double *out) {
                        switch (op) {
                        case rust::VisionOp::CooldownVersionMatches: {
                            out[0] = cdVersion_ == context_.frameVersion;
                            break;
                        }
                        case rust::VisionOp::ReadHud: {
                            const auto hud = party();
                            out[0] = hud.visible;
                            out[1] = hud.current;
                            out[2] = hud.size;
                            break;
                        }
                        case rust::VisionOp::Now: {
                            out[0] = context_.execution.now();
                            break;
                        }
                        case rust::VisionOp::CooldownExists: {
                            out[0] = cooldowns_.contains(int(a[0]));
                            break;
                        }
                        case rust::VisionOp::CooldownTimestamp: {
                            out[0] = cooldowns_[int(a[0])].timestamp;
                            break;
                        }
                        case rust::VisionOp::CopyCooldowns: {
                            cds = cooldowns_.value(int(a[0]));
                            break;
                        }
                        case rust::VisionOp::SetCooldownTimestamp: {
                            cds.timestamp = a[0];
                            break;
                        }
                        case rust::VisionOp::ImageSize: {
                            out[0] = context_.frame.cols;
                            out[1] = context_.frame.rows;
                            break;
                        }
                        case rust::VisionOp::CooldownArea: {
                            const int w = context_.frame.cols, h = context_.frame.rows;
                            area = relativeBox(context_.frame, cdX(w, h, .82), .86, cdX(w, h, .97), .93);
                            break;
                        }
                        case rust::VisionOp::ReadCooldownText: {
                            if (a[0] != 0)
                                lines = context_.textScaled(area, a[1], a[2]);
                            else
                                lines = context_.text(area, a[1], Filter::InvertWhite);
                            out[0] = double(lines.size());
                            break;
                        }
                        case rust::VisionOp::CooldownTextCenter: {
                            const auto center = lines.at(int(a[0])).center();
                            out[0] = center.x();
                            out[1] = center.y();
                            break;
                        }
                        case rust::VisionOp::ParseCooldown: {
                            match = regex.match(lines.at(int(a[0])).text);
                            out[0] = match.hasMatch();
                            break;
                        }
                        case rust::VisionOp::ParsedCooldown: {
                            out[0] = match.captured(1).toInt() + match.captured(2).toInt() / 10.;
                            break;
                        }
                        case rust::VisionOp::WorkingCooldown: {
                            out[0] = cds.seconds[int(a[0])];
                            break;
                        }
                        case rust::VisionOp::SetWorkingCooldown: {
                            cds.seconds[int(a[0])] = a[1];
                            cds.observedAt[int(a[0])] = cds.timestamp;
                            break;
                        }
                        case rust::VisionOp::FallbackAt: {
                            out[0] = cds.fallbackAt;
                            break;
                        }
                        case rust::VisionOp::SetFallbackAt: {
                            cds.fallbackAt = a[0];
                            break;
                        }
                        case rust::VisionOp::CommitCooldowns: {
                            cooldowns_[int(a[0])] = cds;
                            break;
                        }
                        case rust::VisionOp::StoreCooldownVersion: {
                            cdVersion_ = context_.frameVersion;
                            break;
                        }
                        default:
                            fail("Rust RefreshCooldowns 识别宿主操作无效");
                        }
                    });
}
double CombatVision::cooldown(Skill skill, int index, const FreezeTimeline &time, double now) const {
    const std::array args{double(int(skill)), double(index)};
    return rust::visionRun(rust::VisionMethod::Cooldown, args,
                           [&](rust::VisionOp op, const double *a, double *out) {
                               switch (op) {
                               case rust::VisionOp::CooldownExists: {
                                   out[0] = cooldowns_.contains(int(a[0]));
                                   break;
                               }
                               case rust::VisionOp::CooldownSeconds: {
                                   out[0] = cooldowns_[int(a[1])].seconds[int(a[0])];
                                   break;
                               }
                               case rust::VisionOp::ObservedElapsed: {
                                   out[0] = time.elapsed(now, cooldowns_[int(a[1])].observedAt[int(a[0])]);
                                   break;
                               }
                               default:
                                   fail("Rust Cooldown 识别宿主操作无效");
                               }
                           })[0];
}
static QRect scaled(QRect r, double x, double y) {
    QRect result;
    const std::array args{double(r.x()), double(r.y()), double(r.width()), double(r.height()), x, y};
    rust::visionRun(rust::VisionMethod::Scaled, args, [&](rust::VisionOp op, const double *a, double *out) {
        switch (op) {
        case rust::VisionOp::PixelRound: {
            out[0] = pixelRound(a[0]);
            break;
        }
        case rust::VisionOp::StoreScaled: {
            result = QRect(int(a[0]), int(a[1]), int(a[2]), int(a[3]));
            break;
        }
        default:
            fail("Rust Scaled 识别宿主操作无效");
        }
    });
    return result;
}
bool CombatVision::hasTarget(bool allowShort, bool extended) {
    return targetObservation(allowShort, extended).locked;
}
TargetObservation CombatVision::targetObservation(bool allowShort, bool extended) {
    const auto &colors = context_.nativeRgbImage() ? nativeRgbColors : standardColors;
    QString has, no;
    QStringList names;
    cv::Mat ring, reference;
    QRect area;
    std::optional<Match> raw, yes, absent;
    const std::array args{double(allowShort), double(extended)};
    const auto result = rust::visionRun(
        rust::VisionMethod::Target, args, [&](rust::VisionOp op, const double *a, double *out) {
            switch (op) {
            case rust::VisionOp::CloudMode:
                out[0] = context_.cloudGame();
                break;
            case rust::VisionOp::StreamedMode:
                out[0] = context_.streamedImage();
                break;
            case rust::VisionOp::CloudTargetPrepare:
                area = gameBox(context_.frame, .62, .85, .84, .95);
                raw = best(area, {"has_target_cloud", "no_target_cloud"}, .6);
                break;
            case rust::VisionOp::CloudTargetGold: {
                const auto b = raw->box & QRect(0, 0, context_.frame.cols, context_.frame.rows);
                cv::Mat hsv, gold;
                cv::cvtColor(context_.frame(cv::Rect(b.x(), b.y(), b.width(), b.height())), hsv, cv::COLOR_BGR2HSV);
                cv::inRange(hsv, cv::Scalar(15, 90, 150), cv::Scalar(35, 255, 255), gold);
                out[0] = double(cv::countNonZero(gold)) / (b.width()*b.height());
                break;
            }
            case rust::VisionOp::ImageSize: {
                out[0] = context_.frame.cols;
                out[1] = context_.frame.rows;
                break;
            }
            case rust::VisionOp::TargetNames: {
                const QString suffix = a[0] != 0 ? "_169" : "";
                has = "has_target" + suffix;
                no = "no_target" + suffix;
                names = {has, no};
                break;
            }
            case rust::VisionOp::LoadTargetRing: {
                reference = context_.templates.pattern(has, {context_.frame.cols, context_.frame.rows});
                cv::Mat hsv;
                cv::cvtColor(reference, hsv, cv::COLOR_BGR2HSV);
                cv::inRange(hsv, cv::Scalar(12, 65, 55), cv::Scalar(45, 255, 255), ring);
                break;
            }
            case rust::VisionOp::TargetArea: {
                switch (int(a[0])) {
                case 0:
                    area = scaled(box(has), 1.1, 1.1);
                    break;
                case 1:
                    area = box("box_target_enemy_long");
                    break;
                case 2:
                    area = box("target_box_long2");
                    break;
                case 3:
                    area = box("target_box_short");
                    break;
                case 4:
                    area = scaled(box(has), 1.1, 2);
                    break;
                default:
                    fail("目标区域无效");
                }
                break;
            }
            case rust::VisionOp::FindTargetRaw: {
                raw = best(area, names, a[0]);
                break;
            }
            case rust::VisionOp::RawExists: {
                out[0] = raw.has_value();
                break;
            }
            case rust::VisionOp::RawConfidence: {
                out[0] = raw->confidence;
                break;
            }
            case rust::VisionOp::FindTargetYes: {
                yes = context_.find(
                    has, {.threshold = a[0], .search = area, .grayscale = true, .blurSigma = a[1]});
                break;
            }
            case rust::VisionOp::FindTargetNo: {
                absent = context_.find(
                    no, {.threshold = a[0], .search = area, .grayscale = true, .blurSigma = a[1]});
                break;
            }
            case rust::VisionOp::YesExists: {
                out[0] = yes.has_value();
                break;
            }
            case rust::VisionOp::NoExists: {
                out[0] = absent.has_value();
                break;
            }
            case rust::VisionOp::YesConfidence: {
                out[0] = yes->confidence;
                break;
            }
            case rust::VisionOp::NoConfidence: {
                out[0] = absent->confidence;
                break;
            }
            case rust::VisionOp::AdoptYes: {
                raw = yes;
                break;
            }
            case rust::VisionOp::AdoptNo: {
                raw = absent;
                break;
            }
            case rust::VisionOp::RingCount: {
                out[0] = cv::countNonZero(ring);
                break;
            }
            case rust::VisionOp::RawSizeMatches: {
                out[0] = raw->box.size() == box(has).size();
                break;
            }
            case rust::VisionOp::GoldRatio: {
                const auto b = raw->box;
                const auto evidence=targetRingObservation(
                    context_.frame(cv::Rect(b.x(),b.y(),b.width(),b.height())),reference,!context_.streamedCapture,
                    colors.expandGoldRim);
                out[0]=evidence.distinct() ? evidence.ring : 0;
                break;
            }
            case rust::VisionOp::NameRaw: {
                raw->name = a[0] != 0 ? has : no;
                break;
            }
            case rust::VisionOp::RawHasTarget: {
                out[0] = raw->name == has;
                if (out[0] != 0 && context_.streamedCapture) {
                    const auto b = raw->box;
                    out[0] = raw->confidence >= .75 && targetRingObservation(
                        context_.frame(cv::Rect(b.x(), b.y(), b.width(), b.height())), reference, false,
                        colors.expandGoldRim).distinct();
                }
                break;
            }
            default:
                fail("Rust Target 识别宿主操作无效");
            }
        });
    targetEvidence_={{"matched",result[0]!=0},{"locked",result[1]!=0},{"extended",result[2]!=0},
                     {"frame_sequence",QString::number(context_.frameVersion)}};
    if(raw) {
        const auto b=raw->box;
        targetEvidence_["confidence"]=raw->confidence;
        targetEvidence_["template"]=raw->name;
        targetEvidence_["box"]=QJsonArray{b.x(),b.y(),b.width(),b.height()};
        if(!reference.empty()) {
            const auto e=targetRingObservation(context_.frame(cv::Rect(b.x(),b.y(),b.width(),b.height())),reference,
                                               !context_.streamedCapture,colors.expandGoldRim);
            targetEvidence_["gold_ring"]=e.ring;targetEvidence_["gold_background"]=e.background;
            targetEvidence_["gold_contrast"]=e.ring-e.background;
        }
    }
    return {result[0] != 0, result[1] != 0, result[2] != 0};
}
bool CombatVision::healthBar(bool inCombat) {
    const auto &image = context_.frame;
    const auto &colors = context_.nativeRgbImage() ? nativeRgbColors : standardColors;
    // Desktop frames also contain the player HUD and remote-client chrome.
    // Those red strips cannot count as enemy health, even during a rotation.
    if (context_.streamedCapture) {
        const auto area = gameBox(image, .08, .10, .86, .84);
        const auto bars = colorRectangles(image, colors.normalHealth,
            std::max(12., image.cols * 40. / 3840.), std::max(2., image.rows * 9. / 2160.),
            std::max(6., image.rows * 27. / 2160.), area, context_.streamedImage() ? .6 : .95);
        for (const auto &bar : bars)
            if (bar.box.width() >= bar.box.height() * 4 && bar.box.width() <= image.cols * .28)
                return true;
        const auto bossArea = Templates::anchored({1269, 58, 1264, 142}, {3840, 2160},
                                                 {image.cols, image.rows}, true, true);
        const auto bossBars = colorRectangles(image, colors.bossHealth,
            std::max(12., image.cols * 40. / 3840.), std::max(2., image.rows * 11.7 / 2160.),
            image.rows * 32. / 2160., bossArea, context_.streamedImage() ? .85 : .95);
        if (std::any_of(bossBars.begin(), bossBars.end(), [](const auto &bar) {
            return bar.box.width() >= bar.box.height() * 6;
        })) return true;
        if (inCombat && context_.streamedImage()) {
            // Some bosses draw a continuous gold-to-red fill above a pale
            // stagger gauge. The red-only range sees only part of that fill.
            const auto top = gameBox(image, .34, .048, .66, .065);
            cv::Mat hsv, warm;
            cv::cvtColor(image(cv::Rect(top.x(), top.y(), top.width(), top.height())), hsv, cv::COLOR_BGR2HSV);
            cv::inRange(hsv, cv::Scalar(0, 145, 212), cv::Scalar(32, 255, 255), warm);
            const auto lower = gameBox(image, .36, .069, .62, .083);
            cv::Mat pale;
            cv::inRange(image(cv::Rect(lower.x(), lower.y(), lower.width(), lower.height())),
                        cv::Scalar(210, 210, 210), cv::Scalar(255, 255, 255), pale);
            const auto hasLongLine = [](const cv::Mat &mask, double coverage) {
                for (int y = 0; y < mask.rows; ++y) {
                    if (cv::countNonZero(mask.row(y)) >= mask.cols * coverage) return true;
                }
                return false;
            };
            return hasLongLine(warm, .65) && hasLongLine(pale, .83);
        }
        return false;
    }
    const std::array args{double(inCombat)};
    return rust::visionRun(
               rust::VisionMethod::Health, args, [&](rust::VisionOp op, const double *a, double *out) {
                   switch (op) {
                   case rust::VisionOp::StreamedMode:
                       out[0] = context_.streamedImage();
                       break;
                   case rust::VisionOp::StreamedHealth: {
                       const auto bars = colorRectangles(image, colors.normalHealth,a[0],a[1],a[2],{},a[3]);
                       out[0] = std::any_of(bars.begin(),bars.end(),[](const auto &b){return b.box.width()>=b.box.height()*3;});
                       if(out[0]==0) {
                           const auto area=Templates::anchored({1269,58,1264,142},{3840,2160},{image.cols,image.rows},true,true);
                           out[0]=colorRectangles(image,colors.bossHealth,a[0],a[1]*1.3,-1,area,.85).size()==1;
                       }
                       break;
                   }
                   case rust::VisionOp::ImageSize: {
                       out[0] = image.cols;
                       out[1] = image.rows;
                       break;
                   }
                   case rust::VisionOp::NormalHealth: {
                       const auto bars=colorRectangles(image, colors.normalHealth, a[0], a[1], a[2]);
                       out[0]=std::any_of(bars.begin(),bars.end(),[&](const auto &bar) {
                           const auto p=bar.box.center();
                           return p.y()<image.rows*.9 &&
                               !(p.x()>image.cols*.87 && p.y()>image.rows*.1) &&
                               !(p.x()<image.cols*.16 && p.y()<image.rows*.23);
                       });
                       break;
                   }
                   case rust::VisionOp::BossHealth: {
                       const auto area = Templates::anchored({1269, 58, 1264, 142}, {3840, 2160},
                                                             {image.cols, image.rows}, true, true);
                       out[0] =
                           double(colorRectangles(image, colors.bossHealth, a[0], a[1], -1, area)
                                      .size());
                       break;
                   }
                   default:
                       fail("Rust Health 识别宿主操作无效");
                   }
               })[0] != 0;
}
bool CombatVision::lowBossHealth() {
    const auto &image = context_.frame;
    if (image.empty())
        return false;
    // A finishing hit may leave a narrow orange/red sliver at the start
    // of the boss bar. The lower stagger gauge is outside this band.
    const auto band = relativeBox(image, .34, .042, .46, .072);
    cv::Mat hsv, mask, red;
    cv::cvtColor(image(cv::Rect(band.x(), band.y(), band.width(), band.height())), hsv, cv::COLOR_BGR2HSV);
    cv::inRange(hsv, cv::Scalar(0, 105, 140), cv::Scalar(37, 255, 255), mask);
    cv::inRange(hsv, cv::Scalar(174, 105, 140), cv::Scalar(179, 255, 255), red);
    mask |= red;
    cv::Mat labels, stats, centers;
    const int components = cv::connectedComponentsWithStats(mask, labels, stats, centers);
    for (int i = 1; i < components; ++i) {
        const int x = stats.at<int>(i, cv::CC_STAT_LEFT) + band.x();
        const int y = stats.at<int>(i, cv::CC_STAT_TOP) + band.y();
        const int w = stats.at<int>(i, cv::CC_STAT_WIDTH);
        const int h = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        if (x < image.cols * .347 || x > image.cols * .376 ||
            y < image.rows * .045 || y > image.rows * .065 ||
            w < std::max(3, pixelRound(image.cols * .002)) || w > image.cols * .11 ||
            h < std::max(2, pixelRound(image.rows * .004)) || h > image.rows * .016 ||
            stats.at<int>(i, cv::CC_STAT_AREA) < w * h * .55)
            continue;
        const auto title = relativeBox(image, .35, .002, .65, .048);
        return enemyLevelConfirmed(context_.text(title, .65)) ||
               (context_.streamedImage() && enemyLevelConfirmed(context_.textScaled(title, .65, 2.)));
    }
    return false;
}
bool CombatVision::shieldedBossHealth() {
    const auto &image = context_.frame;
    if (image.empty()) return false;
    // Some shielded phases replace the red bar and hide the lower stagger gauge.
    const auto upper = relativeBox(image, .347, .047, .424, .066);
    const auto lower = relativeBox(image, .347, .070, .424, .083);
    cv::Mat hsv, gold, pale;
    cv::cvtColor(image(cv::Rect(upper.x(), upper.y(), upper.width(), upper.height())), hsv, cv::COLOR_BGR2HSV);
    cv::inRange(hsv, cv::Scalar(14, 145, 200), cv::Scalar(37, 255, 255), gold);
    const auto lowerImage = image(cv::Rect(lower.x(), lower.y(), lower.width(), lower.height()));
    cv::inRange(lowerImage, cv::Scalar(210, 210, 210), cv::Scalar(255, 255, 255), pale);
    const auto hasLine = [](const cv::Mat &mask, double coverage, int rows) {
        int streak = 0;
        for (int y = 0; y < mask.rows; ++y) {
            if (cv::countNonZero(mask.row(y)) >= mask.cols * coverage) {
                if (++streak >= rows)
                    return true;
            } else {
                streak = 0;
            }
        }
        return false;
    };
    if (!hasLine(gold, .75, 1) && !hasLine(gold, .35, std::max(2, pixelRound(image.rows / 360.))))
        return false;
    if (!hasLine(pale, .75, 1) && !context_.find("boss_break_shield", {.threshold = .8})) {
        // The lower gauge can be gold while the boss is charging a skill.
        cv::Mat lowerGold;
        cv::cvtColor(lowerImage, hsv, cv::COLOR_BGR2HSV);
        cv::inRange(hsv, cv::Scalar(14, 145, 200), cv::Scalar(37, 255, 255), lowerGold);
        if (!hasLine(lowerGold, .75, 2))
            return false;
    }
    const auto title = relativeBox(image, .35, .002, .65, .048);
    return enemyLevelConfirmed(context_.text(title, .65)) ||
           (context_.streamedImage() && enemyLevelConfirmed(context_.textScaled(title, .65, 2.)));
}
bool CombatVision::shiftedHealthBar() {
    const auto &image = context_.frame;
    cv::Mat mask;
    cv::Rect b;
    size_t selectedContour = 0;
    QRect levelArea;
    std::vector<std::vector<cv::Point>> contours;
    QVector<Match> bars;
    return rust::visionRun(
               rust::VisionMethod::ShiftedHealth, {}, [&](rust::VisionOp op, const double *a, double *out) {
                   switch (op) {
                   case rust::VisionOp::ImageSize: {
                       out[0] = image.cols;
                       out[1] = image.rows;
                       break;
                   }
                   case rust::VisionOp::PixelRound: {
                       out[0] = pixelRound(a[0]);
                       break;
                   }
                   case rust::VisionOp::PrepareTopHealth: {
                       const auto top = relativeBox(image, .28, .025, .72, .09);
                       cv::Mat hsv, upper;
                       cv::cvtColor(image(cv::Rect(top.x(), top.y(), top.width(), top.height())), hsv,
                                    cv::COLOR_BGR2HSV);
                       cv::inRange(hsv, cv::Scalar(0, 90, 120), cv::Scalar(35, 255, 255), mask);
                       cv::inRange(hsv, cv::Scalar(170, 90, 120), cv::Scalar(179, 255, 255), upper);
                       mask |= upper;
                       cv::findContours(mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
                       break;
                   }
                   case rust::VisionOp::ContourCount: {
                       out[0] = double(contours.size());
                       break;
                   }
                   case rust::VisionOp::SelectContour: {
                       selectedContour = size_t(a[0]);
                       b = cv::boundingRect(contours.at(selectedContour));
                       break;
                   }
                   case rust::VisionOp::ContourBounds: {
                       out[0] = b.width;
                       out[1] = b.height;
                       out[2] = b.y;
                       break;
                   }
                   case rust::VisionOp::ContourAreaRatio: {
                       out[0] = cv::contourArea(contours.at(size_t(selectedContour))) / b.area();
                       break;
                   }
                   case rust::VisionOp::TopLevelArea: {
                       levelArea = relativeBox(image, .3, 0, .7, .052);
                       break;
                   }
                   case rust::VisionOp::ReadLevel: {
                       if (a[0] == 0)
                           out[0] = enemyLevelConfirmed(context_.text(levelArea, a[1]));
                       else
                           out[0] = enemyLevelConfirmed(context_.textScaled(levelArea, a[1], a[2]));
                       break;
                   }
                   case rust::VisionOp::ReadShiftedBars: {
                       bars = shiftedBarCandidates(image);
                       out[0] = double(bars.size());
                       break;
                   }
                   case rust::VisionOp::ShiftedBarPosition: {
                       const auto &r = bars.at(int(a[0])).box;
                       out[0] = r.x();
                       out[1] = r.y();
                       break;
                   }
                   case rust::VisionOp::ShiftedBarSize: {
                       const auto &r = bars.at(int(a[0])).box;
                       out[0] = r.width();
                       out[1] = r.height();
                       break;
                   }
                   case rust::VisionOp::SetLevelArea: {
                       levelArea = QRect(int(a[0]), int(a[1]), int(a[2]), int(a[3]));
                       break;
                   }
                   default:
                       fail("Rust ShiftedHealth 识别宿主操作无效");
                   }
               })[0] != 0;
}
bool CombatVision::deathDialog() {
    return rust::visionRun(
               rust::VisionMethod::Death, {}, [&](rust::VisionOp op, const double *a, double *out) {
                   switch (op) {
                   case rust::VisionOp::DeathAnchor: {
                       if (a[0] == 0)
                           out[0] = bool(matchingText(context_.text(.15, .14, .85, .40),
                                                      "^(?:选择复苏物品|選擇復甦物品|失去意识|失去意識|"
                                                      "Select\\s+Revival\\s+Item|Unconscious)$"));
                       else
                           out[0] = bool(matchingText(context_.text(.35, .65, .82, .93),
                                                      "^(?:复苏|復甦|确认|確認|Revive|Confirm)$"));
                       break;
                   }
                   default:
                       fail("Rust Death 识别宿主操作无效");
                   }
               })[0] != 0;
}
std::optional<bool> CombatVision::challengeResult() {
    QVector<TextLine> titles;
    const auto result = rust::visionRun(
        rust::VisionMethod::Challenge, {}, [&](rust::VisionOp op, const double *a, double *out) {
            switch (op) {
            case rust::VisionOp::ReadChallengeTitles: {
                titles = context_.text(.2, .12, .8, .55);
                break;
            }
            case rust::VisionOp::ChallengeTitle: {
                const QString pattern =
                    a[0] != 0 ? "^(?:挑战成功|挑戰成功|Challenge\\s*(?:Success|Complete|Completed))$"
                              : "^(?:挑战失败|挑戰失敗|Challenge\\s*Failed)$";
                out[0] = bool(matchingText(titles, pattern));
                break;
            }
            case rust::VisionOp::ChallengeButton: {
                out[0] = bool(matchingText(
                    context_.text(.2, .6, .8, .95),
                    "^(?:确认成绩|確認成績|再次挑战|再次挑戰|重新挑战|重新挑戰|返回深塔|Confirm\\s*(?:Score|"
                    "Results?)|Challenge\\s*Again|Retry\\s*Challenge|Return\\s*to\\s*Tower)$"));
                break;
            }
            default:
                fail("Rust Challenge 识别宿主操作无效");
            }
        });
    if (result[0] == 0)
        return {};
    return result[1] != 0;
}
bool CombatVision::forte(Forte kind) {
    const std::array args{double(int(kind))};
    return rust::visionRun(
               rust::VisionMethod::Forte, args, [&](rust::VisionOp op, const double *a, double *out) {
                   switch (op) {
                   case rust::VisionOp::MouseForte: {
                       out[0] = bool(context_.find("mouse_forte", {.threshold = a[0],
                                                                   .horizontal = a[1],
                                                                   .vertical = a[2],
                                                                   .filter = Filter::Binary244}));
                       break;
                   }
                   case rust::VisionOp::ResonanceForte: {
                       out[0] = bool(context_.find(
                           "e_forte", {.threshold = a[0], .horizontal = a[1], .filter = Filter::Binary220}));
                       break;
                   }
                   case rust::VisionOp::BarForte: {
                       const auto r = Templates::anchored({2251, 1993, 60, 23}, {3840, 2160},
                                                          {context_.frame.cols, context_.frame.rows}, true);
                       out[0] = colorPercentage(context_.frame, r, {250, 246, 244}, {255, 255, 255});
                       break;
                   }
                   default:
                       fail("Rust Forte 识别宿主操作无效");
                   }
               })[0] != 0;
}
double CombatVision::white(const QString &name) {
    QRect area;
    return rust::visionRun(
        rust::VisionMethod::White, {}, [&](rust::VisionOp op, const double *a, double *out) {
            switch (op) {
            case rust::VisionOp::WhiteArea: {
                area = box(name);
                break;
            }
            case rust::VisionOp::WhiteRatio: {
                out[0] = colorPercentage(context_.frame, area, {a[0], a[0], a[0]}, {255, 255, 255});
                break;
            }
            case rust::VisionOp::WhiteSize: {
                out[0] = area.width();
                out[1] = area.height();
                break;
            }
            default:
                fail("Rust White 识别宿主操作无效");
            }
        })[0];
}
} // namespace okww::runtime
