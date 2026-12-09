#include "workflow_cpp_common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

[[noreturn]] void failOp(const WorkflowRunner &r, Op op, double code) {
    r.action(op, {code});
    throw HostError{kHostError};
}

double minimum(double a, double b) { return b < a ? b : a; }
double maximum(double a, double b) { return a < b ? b : a; }

std::optional<int> pixelRound(double value) {
    if (!std::isfinite(value) || value < double((std::numeric_limits<int32_t>::min)()) ||
        value > double((std::numeric_limits<int32_t>::max)())) {
        return std::nullopt;
    }
    const double fl = std::floor(value);
    const double frac = value - fl;
    if (frac < 0.5) return int(fl);
    if (frac > 0.5) return int(fl + 1.0);
    return (std::fmod(fl, 2.0) == 0.0) ? int(fl) : int(fl + 1.0);
}

std::optional<std::array<double, 5>> echoLayout(int width, int height, int targetWidth,
                                                int targetHeight) {
    const double gain = (std::min)(double(targetWidth) / double(width),
                                   double(targetHeight) / double(height));
    const auto w = pixelRound(double(width) * gain);
    const auto h = pixelRound(double(height) * gain);
    if (!w.has_value() || !h.has_value()) return std::nullopt;
    const auto left = pixelRound(double(targetWidth - *w) / 2. - 0.1);
    const auto top = pixelRound(double(targetHeight - *h) / 2. - 0.1);
    if (!left.has_value() || !top.has_value()) return std::nullopt;
    return std::array<double, 5>{gain, double(*w), double(*h), double(*left), double(*top)};
}

std::array<double, 3> countConcertoRing(const WorkflowRunner &r, double minArea) {
    if (r.flag(Op::RingImageEmpty) || !r.flag(Op::RingImageBgr) ||
        r.scalar(Op::RingHeight) < 4. || r.scalar(Op::RingWidth) < 4.) {
        r.action(Op::RingInvalidImage);
        throw HostError{kHostError};
    }
    const int width = int(r.scalar(Op::RingWidth));
    const int height = int(r.scalar(Op::RingHeight));
    const int cx = width / 2;
    const int cy = height / 2;
    r.action(Op::RingCreateMask);
    r.action(Op::RingDrawOuter, {double(cx), double(cy), std::ceil(double(height) * 0.42261)});
    r.action(Op::RingDrawInner, {double(cx), double(cy), std::floor(double(height) * 0.35119)});
    r.action(Op::RingMaskImage);
    r.action(Op::RingThreshold);
    r.action(Op::RingClose);
    r.action(Op::RingRestoreStripe,
             {double(cx + 1), double(cy - 1), double(width - cx - 1), 3.});
    const int count = int(r.scalar(Op::RingComponents));
    double area = 0.;
    bool full = false;
    int components = 0;
    for (int label = 1; label < count; ++label) {
        const double l = double(label);
        const double w = r.scalar(Op::RingStatistic, {l, 0.});
        const double h = r.scalar(Op::RingStatistic, {l, 1.});
        if (w * h < minArea) continue;
        r.action(Op::RingSelectComponent, {l});
        r.action(Op::RingFindContours);
        if (r.scalar(Op::RingContourCount) == 1.) {
            const double epsilon = 0.05 * r.scalar(Op::RingContourArcLength);
            r.action(Op::RingApproxPolygon, {epsilon});
            if (r.scalar(Op::RingPolygonSize) >= 4. && r.flag(Op::RingPolygonConvex)) {
                full = true;
            }
            r.action(Op::RingDropPolygon);
        }
        area = r.scalar(Op::RingStatistic, {l, 2.});
        components += 1;
        r.action(Op::RingDropComponent);
    }
    if (components > 1) {
        full = false;
        area = 0.;
    }
    return {area, full ? 1. : 0., double(components)};
}

double detectConcerto(const WorkflowRunner &r) {
    r.action(Op::ConcertoRegion);
    if (!r.flag(Op::ConcertoRegionContained)) {
        r.action(Op::ConcertoInvalidRegion);
        throw HostError{kHostError};
    }
    if (r.scalar(Op::ConcertoRingIndex) < 0.) {
        double best = 0.;
        int element = -1;
        for (int index = 0; index < 6; ++index) {
            const double p = r.scalar(Op::ConcertoColorRatio, {double(index)});
            if (p > best) {
                best = p;
                element = index;
            }
        }
        if (element < 0) {
            r.action(Op::ConcertoSetCurrent, {0.});
            return 0.;
        }
        r.action(Op::ConcertoSetRingIndex, {double(element)});
    }
    if (r.scalar(Op::ConcertoRingIndex) >= 6.) {
        r.action(Op::ConcertoInvalidIndex);
        throw HostError{kHostError};
    }
    const double percent = r.scalar(Op::ConcertoCountRing);
    r.action(Op::ConcertoSetCurrent, {percent});
    return percent;
}

void ocrCheckpoint(const WorkflowRunner &r) {
    if (r.flag(Op::OcrHasCheckpoint)) r.action(Op::Checkpoint);
}

void templateCheckpoint(const WorkflowRunner &r) {
    if (r.flag(Op::TemplateHasCheckpoint)) r.action(Op::Checkpoint);
}

void storeLabels(const WorkflowRunner &r) {
    const int n = int(r.scalar(Op::StoreCategoryCount));
    for (int i = 0; i < n; ++i) r.action(Op::StoreIndexCategory, {double(i)});
}

} // namespace

bool runVisionServices(const WorkflowRunner &r, WorkflowMethod method, const double *a,
                       size_t count, std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    // CombatImages
    case WorkflowMethod::CountConcertoRing:
        out = countConcertoRing(r, a[0]);
        return true;
    case WorkflowMethod::DetectConcerto:
        out[0] = detectConcerto(r);
        return true;
    case WorkflowMethod::GaugeColorPipeline:
    case WorkflowMethod::GaugePhoebePipeline:
    case WorkflowMethod::GaugeStripedPipeline: {
        if (r.flag(Op::GaugeImageEmpty)) return true;
        r.action(Op::GaugeThreshold);
        if (method == WorkflowMethod::GaugeColorPipeline) {
            out[0] = r.scalar(Op::GaugeMaskRatio);
        } else if (method == WorkflowMethod::GaugePhoebePipeline) {
            out[0] = r.scalar(Op::GaugePhoebeAnalyze, {a[0], a[1], a[2], a[3]});
        } else {
            const auto stripe = r.call(Op::GaugeFindStripe);
            out[0] = r.scalar(Op::GaugeStripedRatio, {stripe[0], stripe[1]});
        }
        return true;
    }
    case WorkflowMethod::GaugeRingPipeline: {
        if (r.flag(Op::GaugeImageEmpty)) return true;
        const auto radii = r.call(Op::GaugeRingBounds, {a[0], a[1], a[2]});
        if (radii[0] == 0.) return true;
        r.action(Op::GaugeCreateRing);
        if (radii[2] > 0.) r.action(Op::GaugeOuterCircle, {radii[2]});
        if (radii[1] > 0.) r.action(Op::GaugeInnerCircle, {radii[1]});
        if (a[2] != 0.) {
            r.action(Op::GaugeMaskRingImage);
            r.action(Op::GaugeNonzeroMask);
            r.action(Op::GaugeCountNonzeroDenominator);
            r.action(Op::GaugeColorMasked);
            r.action(Op::GaugeDropMasked);
        } else {
            r.action(Op::GaugeCountRingDenominator);
            r.action(Op::GaugeColorImage);
            r.action(Op::GaugeApplyRing);
        }
        out[0] = r.scalar(Op::GaugeRingRatio);
        return true;
    }
    case WorkflowMethod::GaugeStripePipeline:
        if (!r.flag(Op::GaugeGrayType)) {
            out = {-1., -1., 0.};
            return true;
        }
        out = r.call(Op::GaugeStripeAnalyze);
        return true;

    // CommonPreview
    case WorkflowMethod::CommonFrameImage:
        if (r.scalar(Op::CommonPreviewFormat) == 7.) {
            r.action(Op::CommonFrameDecodeJpeg);
            if (r.flag(Op::CommonFrameImageNull)) failOp(r, Op::CommonPreviewFailure, 0.);
            if (!r.flag(Op::CommonFrameSizeMatches)) failOp(r, Op::CommonPreviewFailure, 1.);
            r.action(Op::CommonFrameConvertRgb32);
        } else {
            r.action(Op::CommonFrameCreateRgb32);
            const auto d = r.call(Op::CommonPreviewDimensions);
            if (d[0] > 0. && d[1] > 0.) r.action(Op::CommonFramePixels);
        }
        return true;
    case WorkflowMethod::CommonPreviewImage: {
        const auto d = r.call(Op::CommonPreviewDimensions);
        if (d[0] <= 0. || d[1] <= 0. || r.flag(Op::CommonPreviewTargetEmpty)) return true;
        r.action(Op::CommonPreviewSourceSize);
        const auto target = r.call(Op::CommonPreviewTargetSize);
        if (d[0] > target[0] || d[1] > target[1]) r.action(Op::CommonPreviewScaleSize);
        const int format = int(r.scalar(Op::CommonPreviewFormat));
        if (format == 7) {
            r.action(Op::CommonPreviewScaledFrame);
            return true;
        }
        if (r.flag(Op::CommonPreviewFastCompiled) && d[2] > 0. &&
            (format == 0 || format == 1 || format == 2 || format == 4 || format == 5)) {
            const bool planar = format == 2;
            const int channels = (format == 1) ? 4 : ((format == 0) ? 3 : ((format == 2) ? 1 : 2));
            if (!r.flag(Op::CommonPreviewLengthValid, {planar ? 3. : 2.}) ||
                d[2] < d[0] * double(channels) ||
                ((planar || channels == 2) && int(d[0]) % 2 != 0) ||
                (planar && int(d[1]) % 2 != 0)) {
                failOp(r, Op::CommonPreviewFailure, 2.);
            }
            const Op conv = (channels == 1)
                                ? Op::CommonPreviewNv12
                                : ((channels == 2)
                                       ? (format == 4 ? Op::CommonPreviewYuy2 : Op::CommonPreviewUyvy)
                                       : (channels == 4 ? Op::CommonPreviewBgra : Op::CommonPreviewBgr));
            r.action(conv);
            if (r.flag(Op::CommonPreviewBottomUp) && channels >= 3) r.action(Op::CommonPreviewFlip);
            if (r.flag(Op::CommonPreviewConvertedSizeMatches)) r.action(Op::CommonPreviewReuseConverted);
            else r.action(Op::CommonPreviewResize);
            if (channels == 3 && !r.flag(Op::CommonPreviewBottomUp) &&
                r.flag(Op::CommonPreviewOriginalSizeMatches)) {
                r.action(Op::CommonPreviewCopyBorrowed);
            } else {
                r.action(Op::CommonPreviewOwnConverted);
            }
        } else {
            r.action(Op::CommonPreviewScaledFrame);
        }
        return true;
    }

    // EchoDetection
    case WorkflowMethod::EchoModelInitialize: {
        if (!r.flag(Op::EchoModelExists)) failOp(r, Op::EchoModelFailure, 0.);
        r.action(Op::CompileEchoModel);
        const auto shape = r.call(Op::EchoModelShape);
        if (shape[0] != 4. || shape[1] != 1. || shape[2] != 3.) {
            failOp(r, Op::EchoModelFailure, 1.);
        }
        const auto d = r.call(Op::EchoModelDimensions);
        if (d[0] != d[1] || d[0] < 32. || d[0] > 4096.) failOp(r, Op::EchoModelFailure, 1.);
        r.action(Op::EchoModelStoreDimensions, {d[0], d[1]});
        r.action(Op::CreateEchoRequest);
        return true;
    }
    case WorkflowMethod::EchoModelDetect: {
        if (r.flag(Op::EchoModelHasCheckpoint)) r.action(Op::Checkpoint);
        const auto img = r.call(Op::EchoModelImage);
        if (img[0] != 0. || img[1] == 0. || !std::isfinite(a[0]) || a[0] < 0. || a[0] > 1.) {
            failOp(r, Op::EchoModelFailure, 2.);
        }
        r.action(Op::LockEchoModel);
        const auto src = r.call(Op::EchoModelImageSize);
        const auto tgt = r.call(Op::EchoModelTargetSize);
        const auto layout = echoLayout(int(src[0]), int(src[1]), int(tgt[0]), int(tgt[1]));
        if (!layout.has_value()) {
            r.action(Op::EchoLayoutFailure);
            throw HostError{kHostError};
        }
        r.action(Op::StoreEchoLayout, {(*layout)[0], (*layout)[1], (*layout)[2]});
        r.action(Op::StoreEchoPadding, {(*layout)[3], (*layout)[4]});
        r.action(Op::ResizeEchoImage);
        r.action(Op::PadEchoImage);
        r.action(Op::CreateEchoTensor);
        r.action(Op::FillEchoTensor);
        r.action(Op::SetEchoTensor);
        r.action(Op::InferEchoModel);
        r.action(Op::ReadEchoTensor);
        const auto shape = r.call(Op::EchoPredictionShape);
        if (shape[0] != 3. || shape[1] != 1. || shape[2] < 5. || shape[2] > 1000. ||
            !r.flag(Op::EchoPredictionFloat)) {
            failOp(r, Op::EchoModelFailure, 3.);
        }
        r.action(Op::PostprocessEchoTensor, {a[0]});
        return true;
    }

    // Inference
    case WorkflowMethod::InferenceWait:
        if (a[0] == 0.) {
            r.action(Op::InferenceSynchronous);
        } else {
            r.action(Op::Checkpoint);
            r.action(Op::InferenceStartTimer);
            r.action(Op::InferenceStart);
            try {
                while (!r.flag(Op::InferenceReady, {20.})) {
                    r.action(Op::Checkpoint);
                    if (r.scalar(Op::InferenceElapsedMs) > 10000.) {
                        r.action(Op::InferenceTimeout);
                        throw HostError{kHostError};
                    }
                }
                r.action(Op::Checkpoint);
            } catch (const HostError &) {
                try { r.action(Op::InferenceCancel); } catch (const HostError &) {}
                try { r.action(Op::InferenceDrain); } catch (const HostError &) {}
                throw;
            }
        }
        return true;

    // Imaging
    case WorkflowMethod::ReadImage:
        if (!r.flag(Op::OpenImageFile)) failOp(r, Op::ImagingFailure, 0.);
        r.action(Op::ReadImageBytes);
        r.action(Op::DecodeImageBytes);
        if (r.flag(Op::DecodedImageEmpty)) failOp(r, Op::ImagingFailure, 1.);
        return true;
    case WorkflowMethod::DecodeFrame: {
        const auto sz = r.call(Op::FrameDimensions);
        if (sz[0] <= 0. || sz[1] <= 0. || sz[2] <= 0.) failOp(r, Op::ImagingFailure, 2.);
        const int format = int(r.scalar(Op::FrameFormat));
        if (format == 7) {
            r.action(Op::DecodeMotionJpeg);
            const auto dec = r.call(Op::DecodedFrameSize);
            if (dec[0] != 0. || dec[1] != sz[0] || dec[2] != sz[1]) failOp(r, Op::ImagingFailure, 3.);
            return true;
        }
        const bool planar = (format == 2 || format == 3 || format == 6);
        if (!r.flag(Op::FrameLengthValid, {planar ? 3. : 2.})) failOp(r, Op::ImagingFailure, 4.);
        if (format == 0 || format == 1) {
            const double ch = (format == 0) ? 3. : 4.;
            if (sz[2] < sz[0] * ch) failOp(r, Op::ImagingFailure, 5.);
            r.action(Op::CreateRgbFrame, {ch});
            r.action(ch == 4. ? Op::ConvertBgraFrame : Op::CloneRgbFrame);
            if (r.flag(Op::FrameBottomUp)) r.action(Op::FlipDecodedFrame);
            return true;
        }
        if (int(sz[0]) % 2 != 0 || (planar && int(sz[1]) % 2 != 0)) {
            failOp(r, Op::ImagingFailure, 6.);
        }
        switch (format) {
        case 2:
            if (sz[2] < sz[0]) failOp(r, Op::ImagingFailure, 7.);
            r.action(Op::ConvertNv12Frame);
            break;
        case 6:
            if (sz[2] < sz[0] || int(sz[2]) % 2 != 0) failOp(r, Op::ImagingFailure, 8.);
            r.action(Op::CreateI420Frame);
            for (int y = 0; y < int(sz[1]); ++y) r.action(Op::CopyI420LumaRow, {double(y)});
            for (int p = 0; p < 2; ++p) {
                for (int y = 0; y < int(sz[1]) / 2; ++y) {
                    r.action(Op::CopyI420ChromaRow, {double(p), double(y)});
                }
            }
            r.action(Op::ConvertI420Frame);
            break;
        case 4:
        case 5:
            if (sz[2] < sz[0] * 2.) failOp(r, Op::ImagingFailure, 9.);
            r.action(Op::ConvertPackedYuvFrame, {double(format)});
            break;
        case 3:
            if (sz[2] < sz[0] * 2. || int(sz[2]) % 2 != 0) failOp(r, Op::ImagingFailure, 10.);
            r.action(Op::CreateP010Frame);
            r.action(Op::ReduceP010Frame);
            r.action(Op::ConvertP010Frame);
            break;
        default:
            failOp(r, Op::ImagingFailure, 11.);
        }
        return true;
    }
    case WorkflowMethod::InferenceImage: {
        r.action(Op::DecodeInferenceFrame);
        const double n = r.scalar(Op::InferenceCropCount);
        if (n != 0.) {
            if (n != 4.) failOp(r, Op::ImagingFailure, 12.);
            r.action(Op::ReadInferenceCrop);
            if (!r.flag(Op::InferenceCropValid)) failOp(r, Op::ImagingFailure, 13.);
            r.action(Op::CropInferenceFrame);
        }
        r.action(Op::ReadInferenceSize);
        const auto sz = r.call(Op::InferenceOutputSize);
        if (sz[0] <= 0. || sz[1] <= 0.) failOp(r, Op::ImagingFailure, 14.);
        if (!r.flag(Op::InferenceSizeMatches)) r.action(Op::ResizeInferenceFrame);
        return true;
    }
    case WorkflowMethod::CachedInferenceFrame: {
        if (!r.flag(Op::HasInferenceFrame)) {
            r.action(Op::ClearInferenceSource);
            r.action(Op::ClearInferenceImage);
            return true;
        }
        bool convert = !r.flag(Op::HasInferenceSource);
        if (!convert) {
            for (int f = 0; f < 4; ++f) {
                if (!r.flag(Op::InferenceSourceFieldMatches, {double(f)})) {
                    convert = true;
                    break;
                }
            }
        }
        if (convert) {
            r.action(Op::ConvertInferenceFrame);
            r.action(Op::IncrementInferenceConversions);
        }
        r.action(Op::StoreInferenceFrame);
        r.action(Op::ReturnInferenceImage);
        return true;
    }
    case WorkflowMethod::FilterImage: {
        const int filter = int(a[0]);
        if (filter == 0) {
            r.action(Op::ReturnFilterSource);
            return true;
        }
        if (filter == 6) {
            r.action(r.scalar(Op::FilterSourceChannels) == 3. ? Op::FilterToGray
                                                              : Op::ReturnFilterSource);
            r.action(Op::FilterThreshold, {80., 1.});
            if (r.scalar(Op::FilterSourceChannels) == 3.) r.action(Op::FilterToBgr);
            return true;
        }
        if (filter == 3 || filter == 4) {
            r.action(r.scalar(Op::FilterSourceChannels) == 3. ? Op::FilterToGray
                                                              : Op::ReturnFilterSource);
            r.action(Op::FilterThreshold, {filter == 3 ? 244. : 220., 0.});
            return true;
        }
        const double lower = (filter == 1) ? 244. : (filter == 2 ? 210. : 0.);
        const double upper = (filter == 5) ? 240. : 255.;
        r.action(Op::FilterInRange, {lower, upper});
        r.action(Op::FilterToBgr);
        return true;
    }
    case WorkflowMethod::ColorPercentage: {
        if (!r.flag(Op::ColorBoxValid)) return true;
        r.action(Op::ColorRangeMask);
        const auto sz = r.call(Op::ColorMaskCounts);
        out[0] = sz[0] / sz[1];
        return true;
    }

    // OCR
    case WorkflowMethod::OcrInitialize:
        if (!r.flag(Op::OcrOpenDictionary)) failOp(r, Op::OcrFailure, 0.);
        r.action(Op::OcrAlphabetBlank);
        while (!r.flag(Op::OcrDictionaryEnd)) {
            r.action(Op::OcrReadDictionaryLine);
            while (r.flag(Op::OcrDictionaryLineEnding)) r.action(Op::OcrChopDictionaryLine);
            r.action(Op::OcrAppendDictionaryLine);
        }
        r.action(Op::OcrAlphabetSpace);
        r.action(Op::OcrCompileDetector);
        r.action(Op::OcrCompileRecognizer);
        r.action(Op::OcrCreateDetectorRequest);
        r.action(Op::OcrCreateRecognizerRequest);
        return true;
    case WorkflowMethod::OcrCompile:
        if (!r.flag(Op::OcrModelExists)) failOp(r, Op::OcrFailure, 1.);
        r.action(Op::OcrCompileModel);
        return true;
    case WorkflowMethod::OcrNormalize: {
        r.action(Op::OcrAllocateNormalized, {a[0], a[1], a[2]});
        r.action(Op::OcrZeroNormalized);
        const auto sz = r.call(Op::OcrImageSize);
        const double rw =
            (a[2] != 0.) ? a[1] : (std::min)(a[1], std::ceil(a[0] * sz[0] / sz[1]));
        r.action(Op::OcrResizeNormalized, {rw, a[0]});
        r.action(Op::OcrFillNormalized, {a[2]});
        return true;
    }
    case WorkflowMethod::OcrDetect: {
        const auto img = r.call(Op::OcrImageSize);
        const double ratio = (std::min)(1., 960. / (std::max)(img[0], img[1]));
        const double h = r.scalar(Op::PixelRound, {double(int(img[1] * ratio)) / 32.}) * 32.;
        const double w = r.scalar(Op::PixelRound, {double(int(img[0] * ratio)) / 32.}) * 32.;
        r.action(Op::OcrSetDetectorInput, {(std::max)(h, 32.), (std::max)(w, 32.)});
        r.action(Op::OcrInferDetector);
        r.action(Op::OcrReadDetectionTensor);
        const auto shape = r.call(Op::OcrDetectionShape);
        if (shape[0] != 4. || shape[1] != 1. || shape[2] != 1. || !r.flag(Op::OcrDetectionFloat)) {
            failOp(r, Op::OcrFailure, 2.);
        }
        r.action(Op::OcrDetectionMask);
        r.action(Op::OcrFindContours);
        const int n = (std::min)(1000, int(r.scalar(Op::OcrContourCount)));
        for (int i = 0; i < n; ++i) {
            if (i % 16 == 0) ocrCheckpoint(r);
            r.action(Op::OcrLoadContour, {double(i)});
            const double side = r.scalar(Op::OcrContourMiniBox);
            if (side < 3. || r.scalar(Op::OcrContourScore) < 0.5) continue;
            r.action(Op::OcrExpandContour);
            if (r.scalar(Op::OcrExpandedCount) < 3.) continue;
            if (r.scalar(Op::OcrExpandedMiniBox) < 5.) continue;
            const auto dim = r.call(Op::OcrDetectionSize);
            for (int j = 0; j < 4; ++j) {
                const auto pt = r.call(Op::OcrQuadPoint, {double(j)});
                const double xf = double(float(pt[0]) / float(dim[0]) * float(img[0]));
                const double yf = double(float(pt[1]) / float(dim[1]) * float(img[1]));
                const double x = std::clamp(r.scalar(Op::PixelRound, {xf}), 0., img[0] - 1.);
                const double y = std::clamp(r.scalar(Op::PixelRound, {yf}), 0., img[1] - 1.);
                r.action(Op::OcrStoreQuadPoint, {double(j), x, y});
            }
            const auto norms = r.call(Op::OcrQuadNorms);
            if (norms[0] <= 3. || norms[1] <= 3.) continue;
            r.action(Op::OcrAppendQuad);
        }
        r.action(Op::OcrSortQuads);
        const int qc = int(r.scalar(Op::OcrQuadCount));
        for (int i = 0; i < qc - 1; ++i) {
            for (int j = i; j >= 0; --j) {
                const auto pair = r.call(Op::OcrAdjacentQuads, {double(j)});
                if (std::abs(pair[0]) < 10. && pair[1] < pair[2]) {
                    r.action(Op::OcrSwapQuads, {double(j)});
                } else {
                    break;
                }
            }
        }
        return true;
    }
    case WorkflowMethod::OcrOrient: {
        if (!r.flag(Op::OcrClassifierReady)) {
            r.action(Op::OcrCompileClassifier);
            r.action(Op::OcrCreateClassifierRequest);
        }
        r.action(Op::OcrSetClassifierInput);
        r.action(Op::OcrInferClassifier);
        r.action(Op::OcrReadClassifierTensor);
        if (r.scalar(Op::OcrClassifierSize) != 2. || !r.flag(Op::OcrClassifierFloat)) {
            failOp(r, Op::OcrFailure, 3.);
        }
        const auto scores = r.call(Op::OcrClassifierScores);
        if (scores[1] > double(0.9f) && scores[1] > scores[0]) r.action(Op::OcrRotateImage);
        return true;
    }
    case WorkflowMethod::OcrRecognize: {
        const size_t n = size_t(r.scalar(Op::OcrImageCount));
        std::vector<std::pair<size_t, double>> indices;
        indices.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            const auto sz = r.call(Op::OcrIndexedImageSize, {double(i)});
            indices.emplace_back(i, sz[0] / sz[1]);
        }
        std::sort(indices.begin(), indices.end(), [](const auto &lhs, const auto &rhs) {
            if (lhs.second != rhs.second) {
                if (std::isnan(lhs.second) || std::isnan(rhs.second)) return lhs.first < rhs.first;
                return lhs.second < rhs.second;
            }
            return lhs.first < rhs.first;
        });
        for (const auto &[idx, _] : indices) r.action(Op::OcrAppendImageIndex, {double(idx)});
        r.action(Op::OcrAllocateRecognitionResults, {double(n)});
        for (size_t begin = 0; begin < n; begin += 6) {
            ocrCheckpoint(r);
            const size_t end = (std::min)(begin + 6, n);
            double ratio = 320. / 48.;
            for (size_t i = begin; i < end; ++i) {
                const auto sz = r.call(Op::OcrSortedImageSize, {double(i)});
                const double val = sz[0] / sz[1];
                if (ratio < val) ratio = val;
            }
            const int width = int(48. * ratio);
            if (width > 8192) failOp(r, Op::OcrFailure, 4.);
            r.action(Op::OcrAllocateBatch, {double(end - begin), double(width)});
            for (size_t i = begin; i < end; ++i) {
                r.action(Op::OcrNormalizeBatchItem, {double(i), double(begin), double(width)});
            }
            r.action(Op::OcrSetRecognizerInput);
            r.action(Op::OcrInferRecognizer);
            r.action(Op::OcrReadRecognitionTensor);
            const auto shape = r.call(Op::OcrRecognitionShape);
            if (shape[0] != 3. || shape[1] != double(end - begin) ||
                shape[2] != r.scalar(Op::OcrAlphabetSize) || !r.flag(Op::OcrRecognitionFloat)) {
                failOp(r, Op::OcrFailure, 5.);
            }
            const size_t steps = size_t(r.scalar(Op::OcrRecognitionSteps));
            for (size_t i = 0; i < end - begin; ++i) {
                r.action(Op::OcrClearRecognizedText);
                double score = 0.;
                int selected = 0;
                double last = -1.;
                for (size_t t = 0; t < steps; ++t) {
                    if (t % 32 == 0) ocrCheckpoint(r);
                    const auto tok = r.call(Op::OcrBestToken, {double(i), double(t)});
                    if (tok[0] != 0. && tok[0] != last) {
                        r.action(Op::OcrAppendToken, {tok[0]});
                        score += tok[1];
                        selected += 1;
                    }
                    last = tok[0];
                }
                r.action(Op::OcrStoreRecognizedText,
                         {double(begin + i), selected != 0 ? (score / double(selected)) : 0.});
            }
        }
        return true;
    }
    case WorkflowMethod::OcrRead: {
        ocrCheckpoint(r);
        if (r.flag(Op::OcrImageEmpty)) return true;
        if (!r.flag(Op::OcrImageBgr) || a[0] < 0. || a[0] > 1. || std::isnan(a[0])) {
            failOp(r, Op::OcrFailure, 6.);
        }
        r.action(Op::OcrLock);
        r.action(Op::OcrSetBounds);
        if (r.flag(Op::OcrBoundsEmpty)) return true;
        r.action(Op::OcrSetSource);
        if (a[1] == 0.) {
            r.action(Op::OcrCloneSource);
            if (a[2] != 0.) r.action(Op::OcrOrientCrop);
            r.action(Op::OcrRecognizeSingle);
            if (r.scalar(Op::OcrSingleScore) >= a[0] && !r.flag(Op::OcrSingleEmpty)) {
                r.action(Op::OcrAppendSingleResult);
            }
        } else {
            r.action(Op::OcrDetectSource);
            const size_t n = size_t(r.scalar(Op::OcrDetectedQuadCount));
            for (size_t i = 0; i < n; ++i) {
                ocrCheckpoint(r);
                r.action(Op::OcrCropDetectedQuad, {double(i)});
                if (r.flag(Op::OcrCropEmpty)) continue;
                if (a[2] != 0.) r.action(Op::OcrOrientCrop);
                r.action(Op::OcrStoreCrop, {double(i)});
            }
            r.action(Op::OcrRecognizeCrops);
            const size_t rc = size_t(r.scalar(Op::OcrRecognizedCropCount));
            for (size_t i = 0; i < rc; ++i) {
                if (r.scalar(Op::OcrCropScore, {double(i)}) >= a[0] &&
                    !r.flag(Op::OcrCropTextEmpty, {double(i)})) {
                    r.action(Op::OcrAppendCropResult, {double(i)});
                }
            }
        }
        return true;
    }

    // OcrGeometry
    case WorkflowMethod::OcrMiniBox: {
        r.action(Op::OcrMinimumAreaRect);
        r.action(Op::OcrSortRectPoints);
        const auto y1 = r.call(Op::OcrRectPointYs);
        const int va = y1[1] > y1[0] ? 0 : 1;
        const int vd = 1 - va;
        const auto y2 = r.call(Op::OcrOtherRectPointYs);
        const int vb = y2[1] > y2[0] ? 2 : 3;
        const int vc = 5 - vb;
        r.action(Op::OcrOrderRectPoints, {double(va), double(vb), double(vc)});
        r.action(Op::OcrOrderLastRectPoint, {double(vd)});
        const auto dims = r.call(Op::OcrRotatedRectSize);
        out[0] = minimum(dims[0], dims[1]);
        return true;
    }
    case WorkflowMethod::OcrBoxScore: {
        const auto first = r.call(Op::OcrGeometryPoint, {0.});
        double minX = first[0], maxX = first[0], minY = first[1], maxY = first[1];
        for (int i = 0; i < 4; ++i) {
            const auto p = r.call(Op::OcrGeometryPoint, {double(i)});
            minX = minimum(minX, p[0]);
            maxX = maximum(maxX, p[0]);
            minY = minimum(minY, p[1]);
            maxY = maximum(maxY, p[1]);
        }
        const auto sz = r.call(Op::OcrGeometryScoreSize);
        const double x = std::clamp(std::floor(minX), 0., sz[0] - 1.);
        const double y = std::clamp(std::floor(minY), 0., sz[1] - 1.);
        const double right = std::clamp(std::ceil(maxX), 0., sz[0] - 1.);
        const double bottom = std::clamp(std::ceil(maxY), 0., sz[1] - 1.);
        r.action(Op::OcrSetScoreArea, {x, y, right - x + 1.});
        r.action(Op::OcrSetScoreAreaHeight, {bottom - y + 1.});
        r.action(Op::OcrCreateScoreMask);
        for (int i = 0; i < 4; ++i) {
            const auto p = r.call(Op::OcrGeometryPoint, {double(i)});
            r.action(Op::OcrAppendScorePoint,
                     {double(int(float(p[0]) - float(x))), double(int(float(p[1]) - float(y)))});
        }
        r.action(Op::OcrFillScoreMask);
        out[0] = r.scalar(Op::OcrMeanScore);
        return true;
    }
    case WorkflowMethod::OcrUnclip: {
        r.action(Op::OcrGeometryPolygon);
        const double perim = r.scalar(Op::OcrPolygonPerimeter);
        const double area = std::abs(r.scalar(Op::OcrPolygonArea));
        if (perim <= 0.) return true;
        for (int i = 0; i < 4; ++i) {
            const auto p = r.call(Op::OcrGeometryPoint, {double(i)});
            r.action(Op::OcrAppendClipperPoint, {p[0], p[1]});
        }
        r.action(Op::OcrAddClipperPath);
        r.action(Op::OcrExpandClipperPath, {area * 1.6 / perim});
        r.action(Op::OcrReadExpandedPath);
        return true;
    }
    case WorkflowMethod::OcrTextCrop: {
        const auto wn = r.call(Op::OcrCropWidthNorms);
        const int w = int(maximum(wn[0], wn[1]));
        const auto hn = r.call(Op::OcrCropHeightNorms);
        const int h = int(maximum(hn[0], hn[1]));
        if (w <= 0 || h <= 0) return true;
        r.action(Op::OcrWarpCrop, {double(w), double(h)});
        if (double(h) / double(w) >= 1.5) r.action(Op::OcrRotateTallCrop);
        return true;
    }

    // Templates
    case WorkflowMethod::TemplateAdd: {
        r.action(Op::ReadTemplateDocument);
        const int ic = int(r.scalar(Op::TemplateImageCount));
        for (int i = 0; i < ic; ++i) r.action(Op::LoadTemplateImageRecord, {double(i)});
        const int cc = int(r.scalar(Op::TemplateCategoryCount));
        for (int i = 0; i < cc; ++i) r.action(Op::LoadTemplateCategoryRecord, {double(i)});
        const int ac = int(r.scalar(Op::TemplateAnnotationCount));
        for (int i = 0; i < ac; ++i) {
            r.action(Op::LoadTemplateAnnotation, {double(i)});
            if (r.flag(Op::TemplateAnnotationNameEmpty) ||
                r.scalar(Op::TemplateAnnotationBoxCount) != 4.) {
                failOp(r, Op::TemplateFailure, 0.);
            }
            r.action(Op::TemplateAnnotationPath);
            r.action(Op::NormalizeTemplatePath);
            if (r.flag(Op::TemplatePathAbsolute) && r.flag(Op::TemplatePathHasImages)) {
                r.action(Op::TemplatePathRelative);
            }
            r.action(Op::ResolveTemplatePath);
            const auto origin = r.call(Op::TemplateAnnotationOrigin);
            const auto sz = r.call(Op::TemplateAnnotationSize);
            const double x = r.scalar(Op::PixelRound, {origin[0]});
            const double y = r.scalar(Op::PixelRound, {origin[1]});
            const double right = r.scalar(Op::PixelRound, {origin[0] + sz[0]});
            const double bottom = r.scalar(Op::PixelRound, {origin[1] + sz[1]});
            r.action(Op::SetTemplateSourceBox, {x, y, right - x, bottom - y});
            const bool hc = r.flag(Op::TemplateHasHorizontalName) || r.flag(Op::TemplateHorizontalAnchor);
            const bool vc = r.flag(Op::TemplateHasVerticalName) || r.flag(Op::TemplateVerticalAnchor);
            r.action(Op::SetTemplateSourceAnchors, {hc ? 1. : 0., vc ? 1. : 0.});
            const double kind = r.scalar(Op::TemplateNameKind);
            if (kind != 0.) r.action(Op::SetTemplateSourceFilter, {kind});
            if (r.flag(Op::TemplateSourceExists)) continue;
            r.action(Op::StoreTemplateSource);
        }
        r.action(Op::ClearTemplateCache);
        return true;
    }
    case WorkflowMethod::TemplateScaled:
        if (!r.flag(Op::TemplateSizeMatches)) {
            r.action(Op::ClearTemplateCache);
            r.action(Op::SetTemplateSize);
        }
        if (r.flag(Op::TemplateCached)) {
            r.action(Op::ReturnCachedTemplate);
            return true;
        }
        if (!r.flag(Op::TemplateSourceExists)) failOp(r, Op::TemplateFailure, 1.);
        r.action(Op::ReadTemplateSource);
        if (!r.flag(Op::TemplateImageCached)) r.action(Op::LoadTemplateImage);
        r.action(Op::ReadCachedTemplateImage);
        if (!r.flag(Op::TemplateSourceBoxContained) || r.flag(Op::TemplateSourceBoxEmpty)) {
            failOp(r, Op::TemplateFailure, 2.);
        }
        r.action(Op::AnchorTemplateSource);
        r.action(Op::ResizeTemplateSource);
        r.action(Op::StoreScaledTemplate);
        return true;
    case WorkflowMethod::TemplateFind: {
        templateCheckpoint(r);
        if (r.flag(Op::TemplateFrameEmpty)) return true;
        r.action(Op::LoadScaledFeature);
        r.action(Op::CopyTemplatePattern);
        if (a[7] != 0.) {
            if (!std::isfinite(a[7])) failOp(r, Op::TemplateFailure, 3.);
            r.action(Op::RotateTemplatePattern, {a[7]});
        }
        if (a[3] <= 0. || a[3] > 1. || a[4] <= 0. || a[4] > 1. || std::isnan(a[3]) ||
            std::isnan(a[4])) {
            failOp(r, Op::TemplateFailure, 4.);
        }
        if (a[3] != 1.) {
            const auto sz = r.call(Op::TemplatePatternSize);
            r.action(Op::TrimTemplatePattern, {double((std::max)(1, int(sz[1] * a[3])))});
        }
        if (a[5] != 1.) {
            if (!std::isfinite(a[5]) || a[5] <= 0. || a[5] > 8.) failOp(r, Op::TemplateFailure, 5.);
            r.action(Op::ScaleTemplatePattern, {a[5]});
        }
        if (a[11] != 0.) {
            r.action(Op::UseSpecifiedTemplateArea);
        } else {
            r.action(Op::CopyFeatureSearchBox);
            if (a[4] != 1.) {
                const double rows = r.scalar(Op::TemplateFeatureRows);
                r.action(Op::SetFeatureSearchHeight, {double((std::max)(1, int(rows * a[4])))});
            }
            const auto origin = r.call(Op::TemplateSearchOrigin);
            const auto sz = r.call(Op::TemplateSearchSize);
            const auto frame = r.call(Op::TemplateFrameSize);
            const double x = r.scalar(Op::PixelRound, {origin[0] - frame[0] * a[1]});
            const double y = r.scalar(Op::PixelRound, {origin[1] - frame[1] * a[2]});
            const double right = r.scalar(Op::PixelRound, {origin[0] + sz[0] + frame[0] * a[1]});
            const double bottom = r.scalar(Op::PixelRound, {origin[1] + sz[1] + frame[1] * a[2]});
            r.action(Op::SetTemplateSearchArea, {x, y, right - x, bottom - y});
        }
        r.action(Op::ClipTemplateSearchArea);
        const auto area = r.call(Op::TemplateAreaSize);
        const auto pattern = r.call(Op::TemplatePatternSize);
        if (area[0] < pattern[0] || area[1] < pattern[1]) return true;
        r.action(Op::FilterTemplateSearch);
        if (a[9] != 0.) {
            if (r.scalar(Op::TemplateSearchChannels) > 1.) r.action(Op::GrayTemplateSearch);
            if (r.scalar(Op::TemplatePatternChannels) > 1.) r.action(Op::GrayTemplatePattern);
        }
        if (!r.flag(Op::TemplateTypesMatch)) failOp(r, Op::TemplateFailure, 6.);
        if (a[8] != 0.) {
            if (!std::isfinite(a[8]) || a[8] < 0. || a[8] > 3.) failOp(r, Op::TemplateFailure, 7.);
            r.action(Op::BlurTemplateSearch, {a[8]});
            r.action(Op::BlurTemplatePattern, {a[8]});
            r.action(Op::UseSoftTemplateImages);
        }
        r.action(Op::StoreOriginalTemplateSize);
        double scale = 1.;
        const auto frame = r.call(Op::TemplateFrameSize);
        if (a[6] > 0. && frame[1] >= 1.5 * a[6]) {
            scale = a[6] / frame[1];
            const auto sr = r.call(Op::TemplateSearchImageSize);
            const double w = (std::max)(1., r.scalar(Op::PixelRound, {sr[0] * scale}));
            const double h = (std::max)(1., r.scalar(Op::PixelRound, {sr[1] * scale}));
            r.action(Op::ResizeTemplateSearch, {w, h});
            r.action(Op::ScaleTemplatePattern, {scale});
            const auto sr2 = r.call(Op::TemplateSearchImageSize);
            const auto pt2 = r.call(Op::TemplatePatternSize);
            if (sr2[0] < pt2[0] || sr2[1] < pt2[1]) return true;
        }
        templateCheckpoint(r);
        r.action(Op::MatchTemplateImages);
        templateCheckpoint(r);
        const int limit = a[10] <= 0. ? 1000 : (std::min)(1000, int(a[10]));
        for (int i = 0; i < limit; ++i) {
            if (i % 16 == 0) templateCheckpoint(r);
            const auto val = r.call(Op::BestTemplateMatch);
            if (!std::isfinite(val[0]) || val[0] < a[0]) break;
            const double x = r.scalar(Op::PixelRound, {val[1] / scale});
            const double y = r.scalar(Op::PixelRound, {val[2] / scale});
            r.action(Op::AppendTemplateMatch, {x, y, val[0]});
            const auto pt = r.call(Op::TemplatePatternSize);
            r.action(Op::SuppressTemplateMatch,
                     {val[1] - pt[0] + 1., val[2] - pt[1] + 1., pt[0] * 2. - 1., pt[1] * 2. - 1.});
        }
        return true;
    }
    case WorkflowMethod::TemplateOne:
        r.action(Op::SetSingleTemplateLimit);
        r.action(Op::FindSingleTemplate);
        if (!r.flag(Op::SingleTemplateEmpty)) r.action(Op::ReturnSingleTemplate);
        return true;

    // TemplateStore
    case WorkflowMethod::StoreNextId: {
        const int n = int(r.scalar(Op::StoreItemCount));
        int32_t next = 1;
        for (int i = 0; i < n; ++i) {
            const int32_t id = int32_t(r.scalar(Op::StoreItemId, {double(i)}));
            next = (std::max)(next, id + 1);
        }
        out[0] = double(next);
        return true;
    }
    case WorkflowMethod::StoreWithoutImage: {
        const int n = int(r.scalar(Op::StoreItemCount));
        for (int i = 0; i < n; ++i) {
            if (!r.flag(Op::StoreItemMatchesImage, {double(i)})) {
                r.action(Op::StoreAppendItem, {double(i)});
            }
        }
        return true;
    }
    case WorkflowMethod::StoreDocument:
        r.action(r.flag(Op::StoreDocumentExists) ? Op::StoreReadDocument : Op::StoreEmptyDocument);
        return true;
    case WorkflowMethod::StoreImagePath:
        if (r.flag(Op::StoreNameEmpty) || !r.flag(Op::StoreNameIsFilename) ||
            r.flag(Op::StoreNameHasColon) || r.flag(Op::StoreNameHasBackslash)) {
            failOp(r, Op::StoreFailure, 0.);
        }
        r.action(Op::StoreReturnImagePath);
        return true;
    case WorkflowMethod::StoreImages: {
        r.action(Op::StoreLoadDocument);
        storeLabels(r);
        const int n = int(r.scalar(Op::StoreImageCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::StoreSelectImage, {double(i)});
            r.action(Op::StoreImageSetPath);
            r.action(Op::StoreClearNames);
            const int ac = int(r.scalar(Op::StoreAnnotationCount));
            for (int j = 0; j < ac; ++j) {
                r.action(Op::StoreSelectAnnotation, {double(j)});
                if (r.flag(Op::StoreAnnotationImageEqual)) r.action(Op::StoreAppendLabel);
            }
            r.action(Op::StoreImageSetLabels);
            r.action(Op::StoreAppendImageResult);
        }
        return true;
    }
    case WorkflowMethod::StoreAnnotations: {
        r.action(Op::StoreLoadDocument);
        storeLabels(r);
        const int n = int(r.scalar(Op::StoreAnnotationCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::StoreSelectAnnotation, {double(i)});
            if (r.flag(Op::StoreAnnotationMatchesId)) {
                r.action(Op::StoreRegionSetName);
                r.action(Op::StoreAppendRegionResult);
            }
        }
        return true;
    }
    case WorkflowMethod::StoreAdd: {
        if (r.flag(Op::StoreInputImageNull)) failOp(r, Op::StoreFailure, 1.);
        const auto sz = r.call(Op::StoreInputImageSize);
        if (sz[0] > 16384. || sz[1] > 16384.) failOp(r, Op::StoreFailure, 1.);
        r.action(Op::StoreLoadDocument);
        r.action(Op::StoreReadImages);
        r.action(Op::StoreNextImageId);
        r.action(Op::StoreNewImageName);
        r.action(Op::StoreCreateDirectory);
        r.action(Op::StoreOpenImageFile);
        if (!r.flag(Op::StoreImageFileOpen) || !r.flag(Op::StoreSaveInputImage) ||
            !r.flag(Op::StoreCommitImage)) {
            failOp(r, Op::StoreFailure, 2.);
        }
        r.action(Op::StoreAppendNewImage);
        r.action(Op::StoreSetImages);
        try {
            r.action(Op::StoreWriteDocument);
        } catch (const HostError &) {
            try { r.action(Op::StoreRemoveImageFile); } catch (const HostError &) {}
            throw;
        }
        r.action(Op::StoreReturnImageId);
        return true;
    }
    case WorkflowMethod::StoreSaveAnnotations: {
        r.action(Op::StoreLoadDocument);
        const int n = int(r.scalar(Op::StoreImageCount));
        for (int i = 0; i < n; ++i) {
            if (r.flag(Op::StoreImageMatchesId, {double(i)})) {
                r.action(Op::StoreSelectSourceImage, {double(i)});
            }
        }
        if (r.flag(Op::StoreSourceEmpty)) failOp(r, Op::StoreFailure, 3.);
        r.action(Op::StoreExcludeAnnotations);
        r.action(Op::StoreReadCategories);
        const int wc = int(r.scalar(Op::StoreWorkingCategoryCount));
        for (int i = 0; i < wc; ++i) r.action(Op::StoreIndexLabel, {double(i)});
        const int wa = int(r.scalar(Op::StoreWorkingAnnotationCount));
        for (int i = 0; i < wa; ++i) r.action(Op::StoreIndexUsedLabel, {double(i)});
        const int ir = int(r.scalar(Op::StoreInputRegionCount));
        for (int i = 0; i < ir; ++i) {
            r.action(Op::StoreSelectInputRegion, {double(i)});
            if (r.flag(Op::StoreRegionNameEmpty) || r.flag(Op::StoreRegionNameUsed) ||
                r.scalar(Op::StoreRegionBoxCount) != 4.) {
                failOp(r, Op::StoreFailure, 4.);
            }
            for (int j = 0; j < 4; ++j) {
                if (!r.flag(Op::StoreCoordinateDouble, {double(j)})) failOp(r, Op::StoreFailure, 5.);
                const auto coord = r.call(Op::StoreCoordinate, {double(j)});
                if (!std::isfinite(coord[0]) || coord[0] != coord[1]) failOp(r, Op::StoreFailure, 5.);
            }
            const auto xy = r.call(Op::StoreRegionXY);
            const auto wh = r.call(Op::StoreRegionWH);
            const auto sz = r.call(Op::StoreSourceSize);
            const int32_t x = int32_t(xy[0]), y = int32_t(xy[1]);
            const int32_t w = int32_t(wh[0]), h = int32_t(wh[1]);
            if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > int32_t(sz[0]) ||
                y + h > int32_t(sz[1])) {
                failOp(r, Op::StoreFailure, 6.);
            }
            r.action(Op::StoreMarkUsedName);
            if (!r.flag(Op::StoreLabelExists)) r.action(Op::StoreAppendCategory);
            r.action(Op::StoreAppendAnnotation, {double(w * h)});
        }
        r.action(Op::StoreSetAnnotations);
        r.action(Op::StoreSetCategories);
        r.action(Op::StoreWriteDocument);
        return true;
    }
    case WorkflowMethod::StoreRemove: {
        r.action(Op::StoreLoadDocument);
        const int n = int(r.scalar(Op::StoreImageCount));
        for (int i = 0; i < n; ++i) {
            if (r.flag(Op::StoreImageMatchesId, {double(i)})) {
                r.action(Op::StoreSelectRemovalPath, {double(i)});
            }
        }
        if (r.flag(Op::StoreRemovalPathEmpty)) failOp(r, Op::StoreFailure, 3.);
        r.action(Op::StoreCreateTrash);
        r.action(Op::StoreNewTrashName);
        if (r.flag(Op::StoreRemovalFileExists) && !r.flag(Op::StoreMoveToTrash)) {
            failOp(r, Op::StoreFailure, 7.);
        }
        r.action(Op::StoreExcludeImages);
        r.action(Op::StoreSetImages);
        r.action(Op::StoreExcludeAnnotations);
        r.action(Op::StoreSetAnnotations);
        try {
            r.action(Op::StoreWriteDocument);
        } catch (const HostError &) {
            try { r.action(Op::StoreRestoreFromTrash); } catch (const HostError &) {}
            throw;
        }
        return true;
    }
    case WorkflowMethod::StorePublish: {
        r.action(Op::StoreLoadDocument);
        if (r.scalar(Op::StoreAnnotationCount) == 0.) failOp(r, Op::StoreFailure, 8.);
        r.action(Op::StoreCreateAssetDirectory);
        const int n = int(r.scalar(Op::StoreImageCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::StoreSelectImage, {double(i)});
            r.action(Op::StoreLoadSelectedRegions);
            const int regions = int(r.scalar(Op::StoreSelectedRegionCount));
            if (regions == 0) continue;
            r.action(Op::StoreLoadSourcePixels);
            if (r.flag(Op::StoreSourcePixelsNull)) failOp(r, Op::StoreFailure, 9.);
            r.action(Op::StoreCreateMaskedImage);
            r.action(Op::StoreFillMaskedBlack);
            r.action(Op::StoreCreatePainter);
            for (int j = 0; j < regions; ++j) r.action(Op::StoreDrawRegion, {double(j)});
            r.action(Op::StoreEndPainter);
            r.action(Op::StoreMarkCompressed);
            r.action(Op::StoreNewPublishedName);
            r.action(Op::StoreOpenPublishFile);
            if (!r.flag(Op::StorePublishFileOpen) || !r.flag(Op::StoreSaveMaskedImage) ||
                !r.flag(Op::StoreCommitPublishImage)) {
                failOp(r, Op::StoreFailure, 10.);
            }
            r.action(Op::StoreImageSetPublishedName);
            r.action(Op::StoreAppendWorkingImage);
        }
        r.action(Op::StoreSetImages);
        r.action(Op::StoreWritePublishedDocument);
        if (!r.flag(Op::StoreEnumFileEmpty)) {
            r.action(Op::StoreEnumHeader);
            const int cn = int(r.scalar(Op::StoreCategoryCount));
            for (int i = 0; i < cn; ++i) {
                r.action(Op::StoreEnumSelectLabel, {double(i)});
                r.action(Op::StoreEnumSanitizeName);
                if (r.flag(Op::StoreEnumNameEmpty) || r.flag(Op::StoreEnumFirstDigit) ||
                    r.flag(Op::StoreEnumKeyword)) {
                    r.action(Op::StoreEnumPrefix);
                }
                if (r.flag(Op::StoreEnumNameUsed)) r.action(Op::StoreEnumSuffixId);
                r.action(Op::StoreEnumMarkName);
                r.action(Op::StoreEnumAppendLine);
            }
            r.action(Op::StoreEnumOpenFile);
            r.action(Op::StoreEnumEncodeUtf8);
            if (!r.flag(Op::StoreEnumFileOpen) || !r.flag(Op::StoreEnumWriteBytes) ||
                !r.flag(Op::StoreEnumCommit)) {
                failOp(r, Op::StoreFailure, 11.);
            }
        }
        return true;
    }

    // TextHelpers
    case WorkflowMethod::MonthlyWindowKey: {
        const double day = r.scalar(Op::MonthlyWindowDay);
        if (day < 0.) {
            r.action(Op::MonthlyWindowInvalidHour);
            throw HostError{kHostError};
        }
        r.action(Op::MonthlyWindowCopyPopup);
        r.action(Op::MonthlyWindowSetTime);
        if (day != 0.) r.action(Op::MonthlyWindowAddDays, {day});
        if (!r.flag(Op::MonthlyWindowOffsetAllowed)) return true;
        r.action(Op::MonthlyWindowFormat);
        return true;
    }
    case WorkflowMethod::ContinueMarkerPipeline:
        r.action(Op::ContinueMarkerRegion);
        if (r.flag(Op::ContinueMarkerRegionEmpty)) return true;
        r.action(Op::ContinueMarkerPrepareArea);
        r.action(Op::ContinueMarkerMask);
        r.action(Op::ContinueMarkerContours);
        out[0] = r.scalar(Op::ContinueMarkerExistingRule);
        return true;
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
