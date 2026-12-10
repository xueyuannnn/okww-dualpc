#include "workflow_cpp_common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

[[noreturn]] void failOp(const WorkflowRunner &r, Op op, double code) {
    r.action(op, {code});
    throw HostError{kHostError};
}

double maximum(double a, double b) { return a < b ? b : a; }

bool desktopCaptureIteration(const WorkflowRunner &r, bool &dxgi) {
    r.action(Op::DesktopRunReadRect);
    if (!r.flag(Op::DesktopRunRectInDesktop)) failOp(r, Op::DesktopRunFailure, 1.);
    if (!r.flag(Op::DesktopRunSameSize) && !r.flag(Op::DesktopRunCanResizeWindow)) {
        failOp(r, Op::DesktopRunFailure, 2.);
    }
    if (dxgi) {
        if (!r.flag(Op::DesktopRunHasDuplication)) r.action(Op::DesktopRunCreateDuplication);
        r.action(Op::DesktopRunClearChanged);
        r.action(Op::DesktopRunDuplicationFrame);
        if (!r.flag(Op::DesktopRunImageNull) && r.flag(Op::DesktopRunImageChanged)) {
            r.action(Op::DesktopRunPublishImage);
        } else if (!r.flag(Op::DesktopRunImageNull)) {
            r.action(Op::DesktopRunVerifyUnchanged);
        }
        if (r.flag(Op::DesktopRunImageNull)) {
            if (r.flag(Op::DesktopRunFirstFrameTimedOut)) {
                r.action(Op::DesktopRunReportFirstFrameRetry);
                r.action(Op::DesktopRunTryCompositionAssist);
                r.action(Op::DesktopRunResetDuplication);
                if (r.flag(Op::DesktopRunUseRemoteFallback)) {
                    r.action(Op::DesktopRunMarkRemoteFallback);
                    dxgi = false;
                }
            }
            r.action(Op::DesktopRunWaitMilliseconds, {5.});
            r.action(Op::DesktopRunDropImage);
            r.action(Op::DesktopRunDropRect);
            return true;
        }
        r.action(Op::DesktopRunDropImage);
    } else {
        if (!r.flag(Op::DesktopRunHasGdi)) r.action(Op::DesktopRunCreateGdi);
        r.action(Op::DesktopRunResizeGdi);
        if (!r.flag(Op::DesktopRunBitBlt)) failOp(r, Op::DesktopRunFailure, 3.);
        r.action(Op::DesktopRunGdiFlush);
        r.action(Op::DesktopRunPublishGdi);
    }
    r.action(Op::DesktopRunResetRecovery);
    r.action(Op::DesktopRunClearRecoveryStatus);
    r.action(Op::DesktopRunDropRect);
    return false;
}

void inputTransmit(const WorkflowRunner &r) {
    const double began = r.now();
    bool recovering = false;
    double reported = -1.;
    double dismissedAt = -1.;
    int dismissals = 0;
    for (;;) {
        r.action(Op::Checkpoint);
        try {
            r.action(Op::InputTransportCommand);
            if (recovering && r.flag(Op::InputHasRecovery)) r.action(Op::InputRecoveryReady);
            return;
        } catch (const HostError &) {
            if (!r.flag(Op::InputClassifyBlocked)) throw;
            r.action(Op::ClearException);
            if (!recovering) {
                r.action(Op::InputRelease);
                recovering = true;
            }
            const double elapsed = r.now() - began;
            if (r.flag(Op::InputHasRecovery) && (reported < 0. || elapsed - reported >= 1.)) {
                r.action(Op::InputRecoveryNotice, {elapsed});
                reported = elapsed;
            }
            if (r.flag(Op::InputDismissBlocked) && dismissals < 3 &&
                (dismissedAt < 0. || elapsed - dismissedAt >= 1.)) {
                dismissals += 1;
                dismissedAt = elapsed;
                try {
                    r.action(Op::InputTransportEscape, {1.});
                    r.action(Op::ExecutionWait, {0.05});
                    r.action(Op::InputTransportEscape, {0.});
                } catch (const HostError &) {
                    const bool blocked = r.flag(Op::InputIsBlocked);
                    r.action(Op::InputRelease);
                    if (!blocked) throw;
                    r.action(Op::ClearException);
                }
            }
            if (elapsed >= 120.) failOp(r, Op::InputFailure, 0.);
            r.action(Op::ExecutionWait, {0.1});
        }
    }
}

void inputCounts(const WorkflowRunner &r, double x, double y, bool precise) {
    const bool local = r.flag(Op::InputLocal);
    const double chunk =
        local ? 32767.
              : (precise ? (std::min)(r.scalar(Op::InputConfigNumber, {0.}), 127.)
                         : r.scalar(Op::InputConfigNumber, {0.}));
    if (chunk <= 0.) failOp(r, Op::InputFailure, 1.);
    const double interval =
        local ? 0.
              : (precise ? maximum(r.scalar(Op::InputConfigNumber, {1.}), 0.008)
                         : r.scalar(Op::InputConfigNumber, {1.}));
    const double steps = maximum(1., std::trunc(((std::max)(std::abs(x), std::abs(y)) + chunk - 1.) / chunk));
    if (steps > 100000.) failOp(r, Op::InputFailure, 2.);
    double sentX = 0., sentY = 0.;
    for (int i = 1; i <= int(steps); ++i) {
        const double tx = r.scalar(Op::PixelRound, {x * double(i) / steps});
        const double ty = r.scalar(Op::PixelRound, {y * double(i) / steps});
        r.action(Op::InputSendMove, {tx - sentX, ty - sentY});
        sentX = tx;
        sentY = ty;
        if (interval != 0. && double(i) < steps) r.action(Op::ExecutionWait, {interval});
    }
}

void controllerReleaseAttempt(const WorkflowRunner &r, Op op, std::initializer_list<double> args = {}) {
    try {
        r.action(op, args);
    } catch (const HostError &) {
        r.action(Op::ClearException);
        if (!r.flag(Op::ControllerReleaseHasError)) r.action(Op::ControllerReleaseSaveError);
        r.action(Op::ClearException);
    }
}

void controllerConnectInner(const WorkflowRunner &r) {
    r.action(Op::ControllerConnectResetSequence);
    r.action(Op::ControllerConnectResetLatency);
    if (r.flag(Op::ControllerLifecycleLocal)) {
        if (!r.flag(Op::ControllerLifecycleDryRun)) {
            if (r.flag(Op::ControllerConnectTargetEnabled)) r.action(Op::ControllerConnectCreateTarget);
            if (r.flag(Op::ControllerConnectDesktopSource)) {
                r.action(Op::ControllerConnectCreateCaptureTarget);
            }
        }
        r.action(Op::ControllerConnectLocalCapability);
        r.action(Op::ControllerConnectMarkConnected);
        return;
    }
    r.action(Op::ControllerConnectUuid);
    if (!r.flag(Op::ControllerLifecycleDryRun)) {
        r.action(Op::ControllerConnectSocket);
        r.action(Op::ControllerConnectAddress);
        r.action(Op::ControllerConnectParseAddress);
        if (!r.flag(Op::ControllerLifecycleSocketValid) || !r.flag(Op::ControllerConnectPeer)) {
            failOp(r, Op::ControllerLifecycleFailure, 0.);
        }
    }
    r.action(Op::ControllerConnectExchange);
    r.action(Op::ControllerConnectNetCapability);
    r.action(Op::ControllerConnectMarkConnected);
    r.action(Op::ControllerLifecycleRelease);
}

void backendStartInner(const WorkflowRunner &r) {
    if (r.flag(Op::BackendStartSimulation)) {
        for (Op op : {Op::BackendSimCreate, Op::BackendSimDescribe, Op::BackendSimAllocate,
                      Op::BackendSimFormat, Op::BackendSimFill, Op::BackendSimStore,
                      Op::BackendDropTempFrame}) {
            r.action(op);
        }
    } else {
        r.action(Op::BackendStartCreateCapture);
        r.action(Op::BackendStartCapture);
    }
    r.action(Op::BackendStartCreateBox);
    r.action(Op::BackendStartBox);
    if (r.flag(Op::BackendStartLocalProtocol) && !r.flag(Op::BackendStartDryRun)) {
        r.action(Op::BackendStartCreatePhysicalKeys);
    }
    r.action(Op::BackendStartRunning);
    r.action(Op::BackendStartClearError);
    r.action(Op::BackendStartClearInputFault);
}

void backendParseLine(const WorkflowRunner &r) {
    try {
        r.action(Op::BackendServeParseDocument);
        if (!r.flag(Op::BackendServeParseValid) || !r.flag(Op::BackendServeDocumentObject)) {
            r.action(Op::BackendServeInvalidMessage);
            throw HostError{kHostError};
        }
        r.action(Op::BackendServeSuccessReply);
        r.action(Op::BackendServeDropDocument);
    } catch (const HostError &) {
        if (r.scalar(Op::ExceptionKind) != 6.) throw;
        r.action(Op::ClearException);
        r.action(Op::BackendServeDropDocument);
        r.action(Op::BackendServeErrorReply);
        r.action(Op::ClearException);
    }
}

} // namespace

bool runPlatformServices(const WorkflowRunner &r, WorkflowMethod method, const double *a,
                         size_t count, std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    // CaptureTypes
    case WorkflowMethod::CaptureFreeType:
        if (!r.flag(Op::CaptureTypeExists)) return true;
        if (r.flag(Op::CaptureTypeHasFormat)) r.action(Op::CaptureTypeFreeFormat);
        if (r.flag(Op::CaptureTypeHasUnknown)) r.action(Op::CaptureTypeReleaseUnknown);
        if (a[0] != 0.) r.action(Op::CaptureTypeFreeOuter);
        return true;
    case WorkflowMethod::CaptureBitmap: {
        const double fmt = r.scalar(Op::CaptureTypeFormat);
        if ((fmt == 0. || fmt == 1.) &&
            r.scalar(Op::CaptureTypeBytes) >= r.scalar(Op::CaptureTypeMinimum, {fmt})) {
            r.action(Op::CaptureTypeBitmap, {fmt});
        }
        return true;
    }
    case WorkflowMethod::CapturePeriod: {
        const double fmt = r.scalar(Op::CaptureTypeFormat);
        if (fmt == 0. || fmt == 1.) r.action(Op::CaptureTypePeriod, {fmt});
        return true;
    }

    // CaptureCapabilities
    case WorkflowMethod::CaptureCapabilities: {
        r.action(Op::CaptureCapabilitiesDevices);
        const int n = int(r.scalar(Op::CaptureCapabilitiesDeviceCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::CaptureCapabilitiesEntry, {double(i)});
            r.action(Op::CaptureCapabilitiesConfig);
            r.action(Op::CaptureCapabilitiesSetName, {double(i)});
            r.action(Op::CaptureCapabilitiesSetPath, {double(i)});
            r.action(Op::CaptureCapabilitiesSetIndex, {double(i)});
            try {
                r.action(Op::CaptureCapabilitiesModes);
                const int mc = int(r.scalar(Op::CaptureCapabilitiesModeCount));
                for (int j = 0; j < mc; ++j) {
                    if (r.flag(Op::CaptureCapabilitiesSupported, {double(j)})) {
                        r.action(Op::CaptureCapabilitiesAppendMode, {double(j)});
                    }
                }
                r.action(Op::CaptureCapabilitiesDropModes);
            } catch (const HostError &) {
                if (r.scalar(Op::ExceptionKind) != 6.) throw;
                r.action(Op::ClearException);
                r.action(Op::CaptureCapabilitiesDropModes);
                r.action(Op::CaptureCapabilitiesError);
                r.action(Op::ClearException);
            }
            r.action(Op::CaptureCapabilitiesSetModes);
            r.action(Op::CaptureCapabilitiesAppendEntry);
            r.action(Op::CaptureCapabilitiesDropEntry);
        }
        r.action(Op::CaptureCapabilitiesDropDevices);
        return true;
    }

    // CaptureFlow
    case WorkflowMethod::CapturePublish: {
        if (r.flag(Op::CaptureStopped)) return true;
        const int st = int(r.scalar(Op::CapturePayloadState));
        if (st == 1) {
            r.action(Op::CaptureLock);
            r.action(Op::CaptureSetShortError);
            r.action(Op::CaptureNotifyAll);
            r.action(Op::CaptureUnlock);
            return true;
        }
        if (st == 2) return true;
        if (a[5] != 0.) {
            r.action(Op::CaptureLock);
            bool same = false;
            if (r.flag(Op::CaptureHasLatest)) {
                const auto dim = r.call(Op::CaptureLatestDimensions);
                same = dim[0] == a[0] && dim[1] == a[1] && dim[2] == a[2] &&
                       r.scalar(Op::CaptureLatestFormat) == a[3] &&
                       r.flag(Op::CaptureLatestBottom) == (a[4] != 0.) &&
                       r.flag(Op::CaptureLatestLengthMatches) && r.flag(Op::CaptureContentsMatch);
            }
            if (same) {
                r.action(Op::CaptureCopyLatest);
                r.action(Op::CaptureSetCopiedStamp);
                r.action(Op::CaptureMoveLatest);
                r.action(Op::CaptureIncrementUnchanged);
                r.action(Op::CaptureUnlock);
                return true;
            }
            r.action(Op::CaptureUnlock);
        }
        r.action(Op::CaptureLock);
        const int n = int(r.scalar(Op::CapturePoolSize));
        for (int i = 0; i < n; ++i) {
            if (!r.flag(Op::CapturePoolPresent, {double(i)}) ||
                r.scalar(Op::CapturePoolReferences, {double(i)}) == 1.) {
                if (!r.flag(Op::CapturePoolPresent, {double(i)})) {
                    r.action(Op::CaptureCreatePoolFrame, {double(i)});
                }
                r.action(Op::CaptureUsePoolFrame, {double(i)});
                break;
            }
        }
        r.action(Op::CaptureUnlock);
        if (!r.flag(Op::CaptureHasPublishFrame)) return true;
        r.action(Op::CaptureResizeBytes);
        r.action(Op::CaptureCopyBytes);
        r.action(Op::CaptureAssignFrameFields);
        r.action(Op::CaptureLock);
        r.action(Op::CaptureIncrementSequence);
        r.action(Op::CapturePublishFrame);
        if (r.flag(Op::CaptureShortErrorActive)) r.action(Op::CaptureClearError);
        r.action(Op::CaptureAppendArrival);
        if (r.scalar(Op::CaptureArrivalCount) > 240.) r.action(Op::CapturePopArrival);
        r.action(Op::CaptureSetReady);
        r.action(Op::CaptureUnlock);
        r.action(Op::CaptureNotifyAll);
        return true;
    }
    case WorkflowMethod::CaptureVerifyUnchanged:
        r.action(Op::CaptureLock);
        if (!r.flag(Op::CaptureStopped) && r.flag(Op::CaptureHasLatest) &&
            r.flag(Op::CaptureSourceDesktop)) {
            r.action(Op::CaptureCopyLatest);
            r.action(Op::CaptureSetCopiedStamp);
            r.action(Op::CaptureMoveLatest);
            r.action(Op::CaptureIncrementUnchanged);
        }
        r.action(Op::CaptureUnlock);
        return true;
    case WorkflowMethod::CaptureStart:
        if (r.flag(Op::CaptureThreadJoinable)) failOp(r, Op::CaptureFlowFailure, 0.);
        r.action(Op::CaptureValidate);
        r.action(Op::CaptureCreateThread);
        r.action(Op::CaptureLock);
        if (!r.flag(Op::CaptureWaitStart, {8.})) failOp(r, Op::CaptureFlowFailure, 1.);
        if (r.flag(Op::CaptureHasError)) failOp(r, Op::CaptureFlowFailure, 2.);
        r.action(Op::CaptureUnlock);
        return true;
    case WorkflowMethod::CaptureStop:
        r.action(Op::CaptureMarkStopped);
        r.action(Op::CaptureNotifyAll);
        if (r.flag(Op::CaptureThreadJoinable)) r.action(Op::CaptureJoinThread);
        return true;
    case WorkflowMethod::CaptureError:
        r.action(Op::CaptureLock);
        r.action(Op::CaptureCopyError);
        r.action(Op::CaptureUnlock);
        return true;
    case WorkflowMethod::CaptureDesktopRecovery:
        r.action(Op::CaptureLock);
        r.action(Op::CaptureWriteRecovery);
        r.action(Op::CaptureUnlock);
        return true;
    case WorkflowMethod::CaptureRecovering: {
        r.action(Op::CaptureLock);
        const bool rec = r.flag(Op::CaptureRecoveryActive);
        r.action(Op::CaptureUnlock);
        out[0] = rec ? 1. : 0.;
        return true;
    }
    case WorkflowMethod::CaptureLatest:
        r.action(Op::CaptureLock);
        if (!r.flag(Op::CaptureStopped)) r.action(Op::CaptureCopyLatestOutput);
        r.action(Op::CaptureUnlock);
        return true;
    case WorkflowMethod::CaptureActual:
        r.action(Op::CaptureLock);
        if (!r.flag(Op::CaptureHasLatest)) {
            r.action(Op::CaptureRecoveryState);
        } else {
            r.action(Op::CaptureBasicState);
            r.action(r.flag(Op::CaptureSourceDesktop) ? Op::CaptureLocalBackendState
                                                      : Op::CaptureCardBackendState);
            if (r.flag(Op::CaptureSourceDesktop)) {
                r.action(r.flag(Op::CaptureIsDxgi) ? Op::CaptureNegotiatedRequest
                                                   : Op::CaptureLocalRequest);
            } else {
                r.action(Op::CaptureCardRequest);
            }
            r.action(Op::CaptureRemainingState);
        }
        r.action(Op::CaptureUnlock);
        return true;
    case WorkflowMethod::CaptureFps: {
        r.action(Op::CaptureLock);
        const double fps =
            (r.scalar(Op::CaptureArrivalCount) > 1. && r.flag(Op::CaptureArrivalRecent))
                ? r.scalar(Op::CaptureFpsValue)
                : 0.;
        r.action(Op::CaptureUnlock);
        out[0] = fps;
        return true;
    }
    case WorkflowMethod::CaptureNext:
        r.action(Op::CaptureLock);
        r.action(Op::CaptureWaitNext, {20.});
        if (r.flag(Op::CaptureHasError)) failOp(r, Op::CaptureFlowFailure, 2.);
        if (!r.flag(Op::CaptureStopped) && r.flag(Op::CaptureHasLatest) &&
            r.flag(Op::CaptureNewSequence)) {
            r.action(Op::CaptureCopyLatestOutput);
        }
        r.action(Op::CaptureUnlock);
        return true;
    case WorkflowMethod::CaptureNextReady:
        out[0] = (r.flag(Op::CaptureStopped) || r.flag(Op::CaptureHasError) ||
                  (r.flag(Op::CaptureHasLatest) && r.flag(Op::CaptureNewSequence)))
                     ? 1.
                     : 0.;
        return true;
    case WorkflowMethod::CaptureRun:
        try {
            r.action(Op::CaptureCreateCom);
            r.action(Op::CaptureCheckCom);
            r.action(Op::CaptureDescribeThread);
            r.action(r.flag(Op::CaptureSourceDesktop)
                         ? Op::CaptureRunDesktop
                         : (r.flag(Op::CaptureIsDshow) ? Op::CaptureRunDs : Op::CaptureRunMf));
            r.action(Op::CaptureDropCom);
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 6.) throw;
            r.action(Op::ClearException);
            r.action(Op::CaptureDropCom);
            r.action(Op::CaptureLock);
            r.action(Op::CaptureCaughtError);
            r.action(Op::CaptureUnlock);
            r.action(Op::ClearException);
        }
        r.action(Op::CaptureMarkStopped);
        r.action(Op::CaptureNotifyAll);
        return true;
    case WorkflowMethod::CaptureStartReady:
        out[0] = (r.flag(Op::CaptureReady) || r.flag(Op::CaptureHasError)) ? 1. : 0.;
        return true;
    case WorkflowMethod::CaptureStopReady:
        out = r.call(Op::CaptureStopped);
        return true;

    // CaptureDevices
    case WorkflowMethod::CaptureDsDevices:
        r.action(Op::CaptureDsCreateEnumerator);
        if (!r.flag(Op::CaptureDsClassEnumerator)) return true;
        while (r.flag(Op::CaptureDsNextMoniker)) {
            r.action(Op::CaptureDsBindBag);
            r.action(Op::CaptureDsFriendlyName);
            r.action(Op::CaptureDsDevicePath);
            r.action(Op::CaptureDsAppendDevice);
            r.action(Op::CaptureDsResetMoniker);
            r.action(Op::CaptureDsResetBag);
        }
        return true;
    case WorkflowMethod::CaptureDsDevice: {
        r.action(Op::CaptureDsDeviceList);
        const int n = int(r.scalar(Op::CaptureDeviceListCount));
        for (int i = 0; i < n; ++i) {
            const bool matched = !r.flag(Op::CaptureDevicePathEmpty)
                                     ? r.flag(Op::CaptureDevicePathMatches, {double(i)})
                                     : (!r.flag(Op::CaptureDeviceNameEmpty)
                                            ? r.flag(Op::CaptureDeviceNameMatches, {double(i)})
                                            : r.flag(Op::CaptureDeviceIndexMatches, {double(i)}));
            if (matched) r.action(Op::CaptureDsAppendMatch, {double(i)});
        }
        if (r.scalar(Op::CaptureDsMatchCount) != 1.) failOp(r, Op::CaptureDeviceFailure, 0.);
        r.action(Op::CaptureDsBindDevice);
        return true;
    }
    case WorkflowMethod::CaptureDsPins:
        r.action(Op::CaptureDsEnumeratePins);
        while (r.flag(Op::CaptureDsNextPin)) {
            if (r.scalar(Op::CaptureDsPinDirection) == a[0]) r.action(Op::CaptureDsAppendPin);
            r.action(Op::CaptureDsResetPin);
        }
        return true;
    case WorkflowMethod::CaptureMfDevices: {
        r.action(Op::CaptureMfCreateAttributes);
        r.action(Op::CaptureMfSetVideoSource);
        r.action(Op::CaptureMfEnumerateSources);
        const int n = int(r.scalar(Op::CaptureMfSourceCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::CaptureMfAttachSource, {double(i)});
            r.action(Op::CaptureMfFriendlyName);
            r.action(Op::CaptureMfDevicePath);
            r.action(Op::CaptureMfAppendDevice, {double(i)});
            r.action(Op::CaptureMfResetActivation);
        }
        r.action(Op::CaptureMfFreeSourceArray);
        return true;
    }
    case WorkflowMethod::CaptureMfSource: {
        r.action(Op::CaptureMfDeviceList);
        const int n = int(r.scalar(Op::CaptureDeviceListCount));
        for (int i = 0; i < n; ++i) {
            const bool matched =
                (!r.flag(Op::CaptureDevicePathEmpty) &&
                 r.flag(Op::CaptureDevicePathMatches, {double(i)})) ||
                (r.flag(Op::CaptureDevicePathEmpty) &&
                 (!r.flag(Op::CaptureDeviceNameEmpty)
                      ? r.flag(Op::CaptureDeviceNameMatches, {double(i)})
                      : r.flag(Op::CaptureDeviceIndexMatches, {double(i)})));
            if (matched) {
                r.action(Op::CaptureMfActivateSource, {double(i)});
                return true;
            }
        }
        failOp(r, Op::CaptureDeviceFailure, 1.);
    }
    case WorkflowMethod::CaptureMfMode: {
        r.action(Op::CaptureMfReadSize);
        r.action(Op::CaptureMfReadRate);
        r.action(Op::CaptureMfReadSubtype);
        const double kind = r.scalar(Op::CaptureMfSubtypeKind);
        r.action(kind == 0. ? Op::CaptureMfRgb32Format
                            : (kind == 1. ? Op::CaptureMfRgb24Format : Op::CaptureMfFourccFormat));
        r.action(Op::CaptureMfCopyDimensions);
        const auto ratio = r.call(Op::CaptureMfRateRatio);
        r.action(Op::CaptureMfSetModeRate, {ratio[1] != 0. ? ratio[0] / ratio[1] : 0.});
        return true;
    }
    case WorkflowMethod::CaptureDevices:
        if (r.flag(Op::CaptureDevicesDshow)) {
            r.action(Op::CaptureDevicesDsList);
            const int n = int(r.scalar(Op::CaptureDeviceListCount));
            for (int i = 0; i < n; ++i) r.action(Op::CaptureDevicesAppendDs, {double(i)});
            r.action(Op::CaptureDevicesDropDs);
        } else {
            r.action(Op::CaptureDevicesStartMf);
            r.action(Op::CaptureDevicesMfList);
            const int n = int(r.scalar(Op::CaptureDeviceListCount));
            for (int i = 0; i < n; ++i) r.action(Op::CaptureDevicesAppendMf, {double(i)});
            r.action(Op::CaptureDevicesDropMf);
            r.action(Op::CaptureDevicesStopMf);
        }
        return true;

    // CaptureModes
    case WorkflowMethod::CaptureModes:
        if (r.flag(Op::CaptureModesDshow)) {
            r.action(Op::CaptureModesDsSource);
            r.action(Op::CaptureModesVideoControl);
            r.action(Op::CaptureModesPins);
            const int pins = int(r.scalar(Op::CaptureModesPinCount));
            for (int pin = 0; pin < pins; ++pin) {
                r.action(Op::CaptureModesSelectPin, {double(pin)});
                if (r.flag(Op::CaptureModesStreamConfig)) {
                    const auto caps = r.call(Op::CaptureModesCapabilityCounts);
                    if (caps[0] != 0. && caps[1] >= 0. && caps[1] <= 4096. && caps[2] >= 1. &&
                        caps[2] <= 65536.) {
                        r.action(Op::CaptureModesAllocateCaps);
                        for (int idx = 0; idx < int(caps[1]); ++idx) {
                            if (!r.flag(Op::CaptureModesStreamCaps, {double(idx)})) continue;
                            r.action(Op::CaptureModesReadBitmap);
                            r.action(Op::CaptureModesReadPeriod);
                            if (r.flag(Op::CaptureModesBitmapExists) &&
                                r.flag(Op::CaptureModesPeriodExists) &&
                                r.flag(Op::CaptureModesPositivePeriod)) {
                                r.action(Op::CaptureModesDsMode);
                                if (r.flag(Op::CaptureModesSupported)) {
                                    r.action(Op::CaptureModesAppend);
                                    if (r.flag(Op::CaptureModesHasVideoControl)) {
                                        r.action(Op::CaptureModesInitRates);
                                        if (r.flag(Op::CaptureModesFrameRates, {double(idx)}) &&
                                            r.flag(Op::CaptureModesRatesExist)) {
                                            const double rc = r.scalar(Op::CaptureModesRateCount);
                                            if (rc <= 4096.) {
                                                for (int rate = 0; rate < int(rc); ++rate) {
                                                    if (r.flag(Op::CaptureModesRatePositive,
                                                               {double(rate)})) {
                                                        r.action(Op::CaptureModesSetRate,
                                                                 {double(rate)});
                                                        r.action(Op::CaptureModesAppend);
                                                    }
                                                }
                                            }
                                        }
                                        r.action(Op::CaptureModesFreeRates);
                                    }
                                }
                                r.action(Op::CaptureModesDropMode);
                            }
                            r.action(Op::CaptureModesFreeType);
                        }
                    }
                }
                r.action(Op::CaptureModesDropPinScope);
            }
            r.action(Op::CaptureModesDropDs);
        } else {
            r.action(Op::CaptureModesStartMf);
            r.action(Op::CaptureModesMfSource);
            r.action(Op::CaptureModesMfReader);
            uint32_t index = 0;
            for (;;) {
                if (!r.flag(Op::CaptureModesMfType, {double(index)})) {
                    r.action(Op::CaptureModesDropMfType);
                    break;
                }
                r.action(Op::CaptureModesMfMode);
                if (r.flag(Op::CaptureModesSupported) && r.scalar(Op::CaptureModesModeRate) > 0.) {
                    r.action(Op::CaptureModesAppend);
                }
                r.action(Op::CaptureModesDropMode);
                r.action(Op::CaptureModesDropMfType);
                index += 1;
            }
            r.action(Op::CaptureModesResetReader);
            r.action(Op::CaptureModesShutdownSource);
            r.action(Op::CaptureModesDropMf);
        }
        r.action(Op::CaptureModesSort);
        r.action(Op::CaptureModesUnique);
        return true;
    case WorkflowMethod::CaptureModesSame:
        out[0] = (r.flag(Op::CaptureModesSameWidth) && r.flag(Op::CaptureModesSameHeight) &&
                  r.flag(Op::CaptureModesSameFormat) &&
                  std::abs(r.scalar(Op::CaptureModesRateDifference)) < 0.001)
                     ? 1.
                     : 0.;
        return true;

    // CaptureRunDshow
    case WorkflowMethod::CaptureRunDshow: {
        r.action(Op::CaptureDsRunSource);
        r.action(Op::CaptureDsCreateGraph);
        r.action(Op::CaptureDsAddSource);
        r.action(Op::CaptureDsRunPins);
        const int n = int(r.scalar(Op::CaptureDsRunPinCount));
        for (int pin = 0; pin < n; ++pin) {
            r.action(Op::CaptureDsRunSelectPin, {double(pin)});
            if (r.flag(Op::CaptureDsRunStreamConfig)) {
                const auto caps = r.call(Op::CaptureDsRunCapabilityCounts);
                if (caps[0] != 0. && caps[2] > 0. && caps[2] <= 65536. && caps[1] <= 4096.) {
                    r.action(Op::CaptureDsRunAllocateCaps);
                    for (int idx = 0; idx < int(caps[1]); ++idx) {
                        if (!r.flag(Op::CaptureDsRunStreamCaps, {double(idx)})) continue;
                        r.action(Op::CaptureDsRunReadBitmap);
                        r.action(Op::CaptureDsRunReadPeriod);
                        if (r.flag(Op::CaptureDsRunBitmapExists) &&
                            r.flag(Op::CaptureDsRunPeriodExists) &&
                            r.flag(Op::CaptureDsRunWidthMatches) &&
                            r.flag(Op::CaptureDsRunHeightMatches) &&
                            r.flag(Op::CaptureDsRunFormatMatches)) {
                            const double fps = r.scalar(Op::CaptureDsRunRequestedRate);
                            r.action(Op::CaptureDsRunSetPeriod, {1e7 / fps});
                            if (r.flag(Op::CaptureDsRunSetFormat)) {
                                r.action(Op::CaptureDsRunChoose);
                                break;
                            }
                        }
                        r.action(Op::CaptureDsRunFreeType);
                    }
                }
            }
            r.action(Op::CaptureDsRunDropPinScope);
            if (r.flag(Op::CaptureDsRunSelected)) break;
        }
        r.action(Op::CaptureDsRunDropPins);
        if (!r.flag(Op::CaptureDsRunSelected)) failOp(r, Op::CaptureDsRunFailure, 0.);
        for (Op op : {Op::CaptureDsCreateGrabber, Op::CaptureDsCreateNull, Op::CaptureDsGrabInterface,
                      Op::CaptureDsGrabSetType, Op::CaptureDsFreeChosen, Op::CaptureDsAddGrabber,
                      Op::CaptureDsAddNull, Op::CaptureDsConnectSource, Op::CaptureDsConnectOutput,
                      Op::CaptureDsConnectedType, Op::CaptureDsActualBitmap}) {
            r.action(op);
        }
        if (!r.flag(Op::CaptureDsActualBitmapExists)) {
            r.action(Op::CaptureDsFreeActual);
            failOp(r, Op::CaptureDsRunFailure, 1.);
        }
        r.action(Op::CaptureDsActualDimensions);
        r.action(Op::CaptureDsActualPeriod);
        if (r.flag(Op::CaptureDsActualPeriodExists) && r.flag(Op::CaptureDsActualPositivePeriod)) {
            r.action(Op::CaptureDsNegotiatedRate);
        }
        for (Op op : {Op::CaptureDsActualPixelFormat, Op::CaptureDsActualLayout,
                      Op::CaptureDsFreeActual, Op::CaptureDsCreateCallback, Op::CaptureDsSetOneShot,
                      Op::CaptureDsSetBufferSamples, Op::CaptureDsSetCallback,
                      Op::CaptureDsControlInterface, Op::CaptureDsMediaFilterInterface,
                      Op::CaptureDsUnsetSyncSource, Op::CaptureDsControlRun}) {
            r.action(op);
        }
        while (!r.flag(Op::CaptureDsRunStopped)) r.action(Op::CaptureDsRunWait);
        r.action(Op::CaptureDsControlStop);
        r.action(Op::CaptureDsClearCallback);
        return true;
    }

    // CaptureRunMediaFoundation
    case WorkflowMethod::CaptureRunMediaFoundation: {
        for (Op op : {Op::CaptureMfRunStart, Op::CaptureMfRunSource, Op::CaptureMfRunShutdownGuard,
                      Op::CaptureMfRunAttributes, Op::CaptureMfRunCallback,
                      Op::CaptureMfRunSetCallback, Op::CaptureMfRunLowLatency,
                      Op::CaptureMfRunDisableConverters, Op::CaptureMfRunReader}) {
            r.action(op);
        }
        bool found = false;
        uint32_t index = 0;
        for (;;) {
            if (!r.flag(Op::CaptureMfRunNativeType, {double(index)})) {
                r.action(Op::CaptureMfRunDropNativeType);
                break;
            }
            r.action(Op::CaptureMfRunNativeMode);
            if (r.flag(Op::CaptureMfRunWidthMatches) && r.flag(Op::CaptureMfRunHeightMatches) &&
                r.flag(Op::CaptureMfRunFormatMatches) &&
                std::abs(r.scalar(Op::CaptureMfRunRateDifference)) < 0.02) {
                r.action(Op::CaptureMfRunSetType);
                found = true;
                r.action(Op::CaptureMfRunDropNativeMode);
                r.action(Op::CaptureMfRunDropNativeType);
                break;
            }
            r.action(Op::CaptureMfRunDropNativeMode);
            r.action(Op::CaptureMfRunDropNativeType);
            index += 1;
        }
        if (!found) failOp(r, Op::CaptureMfRunFailure, 0.);
        for (Op op : {Op::CaptureMfRunCurrentType, Op::CaptureMfRunCurrentMode,
                      Op::CaptureMfRunNegotiatedRate, Op::CaptureMfRunPixelFormat}) {
            r.action(op);
        }
        const int32_t s = int32_t(r.scalar(Op::CaptureMfRunReadStride));
        r.action(Op::CaptureMfRunSetStride, {double(std::abs(int64_t(s))), s < 0 ? 1. : 0.});
        if (s == 0) r.action(Op::CaptureMfRunDefaultStride);
        r.action(Op::CaptureMfRunReadSample);
        while (!r.flag(Op::CaptureMfRunStopped)) {
            r.action(Op::CaptureMfRunLockCallback);
            while (!r.flag(Op::CaptureMfRunArrived) && !r.flag(Op::CaptureMfRunStopped)) {
                r.action(Op::CaptureMfRunWait);
            }
            if (r.flag(Op::CaptureMfRunStopped)) {
                r.action(Op::CaptureMfRunDropIteration);
                break;
            }
            for (Op op : {Op::CaptureMfRunCopySample, Op::CaptureMfRunCopyStatus,
                          Op::CaptureMfRunCopyFlags, Op::CaptureMfRunCopyStamp,
                          Op::CaptureMfRunResetSample, Op::CaptureMfRunResetArrived,
                          Op::CaptureMfRunUnlockCallback, Op::CaptureMfRunCheckStatus}) {
                r.action(op);
            }
            if (r.flag(Op::CaptureMfRunBadFlags)) failOp(r, Op::CaptureMfRunFailure, 1.);
            r.action(Op::CaptureMfRunReadSample);
            if (!r.flag(Op::CaptureMfRunHasSample)) {
                r.action(Op::CaptureMfRunDropIteration);
                continue;
            }
            r.action(Op::CaptureMfRunContiguousBuffer);
            r.action(Op::CaptureMfRunLockBuffer);
            try {
                r.action(Op::CaptureMfRunPublish);
            } catch (const HostError &) {
                r.action(Op::ClearException);
                r.action(Op::CaptureMfRunUnlockBuffer);
                r.action(Op::RethrowHandled);
                throw;
            }
            r.action(Op::CaptureMfRunUnlockBuffer);
            r.action(Op::CaptureMfRunDropIteration);
        }
        r.action(Op::CaptureMfRunFlush);
        r.action(Op::CaptureMfRunResetReader);
        return true;
    }

    // DesktopCapture
    case WorkflowMethod::DesktopPacerCreate:
        r.action(Op::DesktopPacerCreateTimer);
        return true;
    case WorkflowMethod::DesktopPacerDestroy:
        if (r.flag(Op::DesktopPacerHasTimer)) r.action(Op::DesktopPacerCloseTimer);
        return true;
    case WorkflowMethod::DesktopPacerWait:
        r.action(Op::DesktopPacerReadRemaining);
        if (!r.flag(Op::DesktopPacerPositiveRemaining) || r.flag(Op::DesktopPacerStopped)) return true;
        r.action(Op::DesktopPacerPrepareDue);
        if (r.flag(Op::DesktopPacerHasTimer) && r.flag(Op::DesktopPacerSetTimer)) {
            while (!r.flag(Op::DesktopPacerStopped)) {
                const double res = r.scalar(Op::DesktopPacerWaitTimer);
                if (res == 0.) return true;
                if (res != 258.) {
                    r.action(Op::DesktopPacerFailure);
                    throw HostError{kHostError};
                }
            }
        } else {
            while (!r.flag(Op::DesktopPacerStopped) && r.flag(Op::DesktopPacerBeforeDeadline)) {
                r.action(Op::DesktopPacerSleep);
            }
        }
        return true;
    case WorkflowMethod::DesktopGdiCreate:
        r.action(Op::DesktopGdiGetScreen);
        if (r.flag(Op::DesktopGdiHasScreen)) r.action(Op::DesktopGdiCreateDc);
        return true;
    case WorkflowMethod::DesktopGdiDestroy:
        if (r.flag(Op::DesktopGdiHasOld)) r.action(Op::DesktopGdiRestoreOld);
        if (r.flag(Op::DesktopGdiHasBitmap)) r.action(Op::DesktopGdiDeleteBitmap);
        if (r.flag(Op::DesktopGdiHasDc)) r.action(Op::DesktopGdiDeleteDc);
        if (r.flag(Op::DesktopGdiHasScreen)) r.action(Op::DesktopGdiReleaseScreen);
        return true;
    case WorkflowMethod::DesktopGdiResize:
        if (!r.flag(Op::DesktopGdiHasScreen) || !r.flag(Op::DesktopGdiHasDc)) {
            failOp(r, Op::DesktopGdiFailure, 0.);
        }
        if (r.flag(Op::DesktopGdiSameSize)) return true;
        if (r.flag(Op::DesktopGdiHasOld)) {
            r.action(Op::DesktopGdiRestoreOld);
            r.action(Op::DesktopGdiClearOld);
        }
        if (r.flag(Op::DesktopGdiHasBitmap)) {
            r.action(Op::DesktopGdiDeleteBitmap);
            r.action(Op::DesktopGdiClearBitmap);
        }
        r.action(Op::DesktopGdiCreateBitmap);
        if (!r.flag(Op::DesktopGdiHasBitmap) || !r.flag(Op::DesktopGdiHasData)) {
            failOp(r, Op::DesktopGdiFailure, 1.);
        }
        r.action(Op::DesktopGdiSelectBitmap);
        r.action(Op::DesktopGdiSetSize);
        return true;

    // DesktopDuplication
    case WorkflowMethod::DesktopDuplicationCreate: {
        r.action(Op::DesktopDupCreateFactory);
        uint32_t adapter = 0;
        while (r.flag(Op::DesktopDupNextAdapter, {double(adapter)})) {
            uint32_t output = 0;
            while (r.flag(Op::DesktopDupNextOutput, {double(output)})) {
                r.action(Op::DesktopDupOutputDesc);
                r.action(Op::DesktopDupScreenRect);
                if (r.flag(Op::DesktopDupAttached) && r.flag(Op::DesktopDupContainsTarget)) {
                    r.action(Op::DesktopDupSelectOutput);
                    r.action(Op::DesktopDupStoreBounds);
                    r.action(Op::DesktopDupStoreRotation);
                    break;
                }
                r.action(Op::DesktopDupResetCandidate);
                output += 1;
            }
            if (r.flag(Op::DesktopDupHasSelected)) {
                r.action(Op::DesktopDupResetCandidate);
                break;
            }
            r.action(Op::DesktopDupResetAdapter);
            r.action(Op::DesktopDupResetCandidate);
            adapter += 1;
        }
        if (!r.flag(Op::DesktopDupHasSelected)) failOp(r, Op::DesktopDupFailure, 0.);
        r.action(Op::DesktopDupCreateDevice);
        r.action(Op::DesktopDupOutputInterface);
        r.action(Op::DesktopDupDuplicateOutput);
        return true;
    }
    case WorkflowMethod::DesktopDuplicationFrame: {
        r.action(Op::DesktopDupClearChanged);
        if (!r.flag(Op::DesktopDupBoundsContain)) failOp(r, Op::DesktopDupFailure, 1.);
        r.action(Op::DesktopDupAcquire);
        if (r.flag(Op::DesktopDupAcquireTimeout)) return true;
        r.action(Op::DesktopDupCheckAcquire);
        r.action(Op::DesktopDupReleaseGuard);
        if (!r.flag(Op::DesktopDupLastNull) && r.flag(Op::DesktopDupPointerOnly)) return true;
        r.action(Op::DesktopDupTextureInterface);
        r.action(Op::DesktopDupTextureDesc);
        const uint32_t rotation = uint32_t(r.scalar(Op::DesktopDupRotation));
        const bool rotated = (rotation != 0 && rotation != 1);
        r.action(Op::DesktopDupCrop);
        r.action(Op::DesktopDupWantedDesc, {rotated ? 1. : 0.});
        if (r.flag(Op::DesktopDupHasStaging)) r.action(Op::DesktopDupCurrentDesc);
        if (!r.flag(Op::DesktopDupHasStaging) || !r.flag(Op::DesktopDupSameWidth) ||
            !r.flag(Op::DesktopDupSameHeight) || !r.flag(Op::DesktopDupSameFormat)) {
            r.action(Op::DesktopDupResetStaging);
            r.action(Op::DesktopDupCreateStaging);
        }
        r.action(rotated ? Op::DesktopDupCopyResource : Op::DesktopDupCopyRegion);
        r.action(Op::DesktopDupMap);
        r.action(Op::DesktopDupUnmapGuard);
        r.action(Op::DesktopDupBorrowImage);
        if (rotated) {
            const double angle = (rotation == 2) ? 90. : (rotation == 3 ? 180. : 270.);
            r.action(Op::DesktopDupCopyRotated, {angle});
        } else {
            r.action(Op::DesktopDupCopyImage);
        }
        r.action(Op::DesktopDupSetChanged);
        return true;
    }

    // DesktopCaptureRun
    case WorkflowMethod::DesktopCaptureRun: {
        r.action(Op::DesktopRunSetDpi);
        r.action(Op::DesktopRunDpiGuard);
        bool dxgi = r.flag(Op::DesktopRunIsDxgi);
        r.action(Op::DesktopRunIdentity);
        r.action(Op::DesktopRunTarget);
        r.action(Op::DesktopRunInitialRect);
        const auto sz = r.call(Op::DesktopRunInitialSize);
        if (sz[0] > 8192. || sz[1] > 8192.) failOp(r, Op::DesktopRunFailure, 0.);
        r.action((dxgi && r.flag(Op::DesktopRunFollowRefresh)) ? Op::DesktopRunDisplayRate
                                                               : Op::DesktopRunConfiguredRate);
        r.action(Op::DesktopRunInterval);
        r.action(Op::DesktopRunPacer);
        r.action(Op::DesktopRunSetNextNow);
        while (!r.flag(Op::DesktopRunStopped)) {
            try {
                if (desktopCaptureIteration(r, dxgi)) continue;
            } catch (const HostError &) {
                if (r.scalar(Op::ExceptionKind) != 6.) throw;
                r.action(Op::ClearException);
                r.action(Op::DesktopRunDropImage);
                r.action(Op::DesktopRunDropRect);
                if (!r.flag(Op::DesktopRunHasRecovery)) r.action(Op::DesktopRunBeginRecovery);
                r.action(Op::DesktopRunRecoveryStatus);
                r.action(Op::DesktopRunResetDuplication);
                r.action(Op::DesktopRunResetGdi);
                if (r.flag(Op::DesktopRunRecoveryExpired)) {
                    r.action(Op::RethrowHandled);
                    throw;
                }
                r.action(Op::DesktopRunWaitMilliseconds, {100.});
                r.action(Op::DesktopRunSetNextNow);
                r.action(Op::ClearException);
                continue;
            }
            r.action(Op::DesktopRunAdvanceNext);
            if (r.flag(Op::DesktopRunNextPast)) r.action(Op::DesktopRunSetNextNow);
            r.action(Op::DesktopRunWaitNext);
        }
        return true;
    }

    // DesktopPlatform
    case WorkflowMethod::DesktopProcessPath: {
        r.action(Op::DesktopProcessOpen);
        if (!r.flag(Op::DesktopProcessExists)) return true;
        const bool ok = r.flag(Op::DesktopProcessQuery);
        r.action(Op::DesktopProcessClose);
        if (ok) r.action(Op::DesktopProcessText);
        return true;
    }
    case WorkflowMethod::DesktopClientRect:
        if (!r.flag(Op::DesktopClientVisible) || r.flag(Op::DesktopClientIconic) ||
            !r.flag(Op::DesktopClientGetRect) || !r.flag(Op::DesktopClientOrigin) ||
            r.scalar(Op::DesktopClientWidth) < 2. || r.scalar(Op::DesktopClientHeight) < 2.) {
            failOp(r, Op::DesktopPlatformFailure, 0.);
        }
        r.action(Op::DesktopClientResult);
        return true;
    case WorkflowMethod::DesktopForegroundClient:
        r.action(Op::DesktopForegroundRead);
        if (!r.flag(Op::DesktopForegroundExists)) failOp(r, Op::DesktopPlatformFailure, 1.);
        r.action(Op::DesktopForegroundRect);
        return true;
    case WorkflowMethod::DesktopDisplayRefresh: {
        for (int attempt = 0; attempt < 3; ++attempt) {
            r.action(Op::DesktopRefreshResetCounts);
            if (!r.flag(Op::DesktopRefreshBufferSizes)) break;
            r.action(Op::DesktopRefreshAllocatePaths);
            r.action(Op::DesktopRefreshAllocateModes);
            const double status = r.scalar(Op::DesktopRefreshQuery);
            if (status == 122.) {
                r.action(Op::DesktopRefreshDropBuffers);
                continue;
            }
            if (status != 0.) {
                r.action(Op::DesktopRefreshDropBuffers);
                break;
            }
            const uint32_t n = uint32_t(r.scalar(Op::DesktopRefreshPathCount));
            for (uint32_t idx = 0; idx < n; ++idx) {
                r.action(Op::DesktopRefreshSelectPath, {double(idx)});
                r.action(Op::DesktopRefreshSourceRequest);
                if (!r.flag(Op::DesktopRefreshGetSource) || !r.flag(Op::DesktopRefreshNameMatches)) {
                    continue;
                }
                r.action(Op::DesktopRefreshPathRate);
                if (r.flag(Op::DesktopRefreshModeIndexValid)) {
                    r.action(Op::DesktopRefreshSelectMode);
                    if (r.flag(Op::DesktopRefreshModeIsTarget)) r.action(Op::DesktopRefreshModeRate);
                }
                const auto rate = r.call(Op::DesktopRefreshRateRatio);
                if (rate[0] != 0. && rate[1] != 0.) {
                    out[0] = rate[0] / rate[1];
                    return true;
                }
            }
            r.action(Op::DesktopRefreshDropBuffers);
            break;
        }
        r.action(Op::DesktopRefreshFallbackInit);
        if (r.flag(Op::DesktopRefreshFallbackQuery)) {
            const double rate = r.scalar(Op::DesktopRefreshFallbackRate);
            if (rate > 1.) {
                out[0] = rate;
                return true;
            }
        }
        failOp(r, Op::DesktopPlatformFailure, 2.);
    }
    case WorkflowMethod::DesktopDxgiDisplay: {
        r.action(Op::DesktopDisplaySelectedName);
        r.action(Op::DesktopDisplayListTargets);
        const int n = int(r.scalar(Op::DesktopDisplayTargetCount));
        for (int idx = 0; idx < n; ++idx) {
            r.action(Op::DesktopDisplaySelectTarget, {double(idx)});
            if (!r.flag(Op::DesktopDisplayIsMonitor)) {
                r.action(Op::DesktopDisplayDropTarget);
                continue;
            }
            if (r.flag(Op::DesktopDisplayNameMatches)) {
                r.action(Op::DesktopDisplayReturnTarget);
                return true;
            }
            if (r.flag(Op::DesktopDisplayIsPrimary)) r.action(Op::DesktopDisplaySavePrimary);
            r.action(Op::DesktopDisplayDropTarget);
        }
        r.action(Op::DesktopDisplayDropTargets);
        if (!r.flag(Op::DesktopDisplayNameEmpty)) failOp(r, Op::DesktopPlatformFailure, 3.);
        if (r.flag(Op::DesktopDisplayPrimaryEmpty)) failOp(r, Op::DesktopPlatformFailure, 4.);
        r.action(Op::DesktopDisplayReturnPrimary);
        return true;
    }
    case WorkflowMethod::DesktopCaptureTarget:
        if (r.flag(Op::DesktopTargetCaptureDxgi)) {
            r.action(Op::DesktopTargetConfiguredDisplay);
        } else {
            r.action(Op::DesktopTargetLocalIdentity);
            r.action(r.flag(Op::DesktopTargetIdentityEmpty) ? Op::DesktopTargetDefaultDisplay
                                                            : Op::DesktopTargetReturnIdentity);
        }
        return true;
    case WorkflowMethod::DesktopInputEnvironment:
        r.action(Op::DesktopEnvironmentForeground);
        r.action(Op::DesktopEnvironmentProcess);
        for (int idx = 0; idx < 8; ++idx) {
            if (r.flag(Op::DesktopEnvironmentKeyDown, {double(idx)})) {
                r.action(Op::DesktopEnvironmentAddModifier, {double(idx)});
            }
        }
        r.action(Op::DesktopEnvironmentResult);
        return true;

    // DesktopIdentity
    case WorkflowMethod::DesktopIdentityCreate:
        if (r.flag(Op::DesktopIdentityIsMonitor)) {
            r.action(Op::DesktopIdentitySearchName);
            r.action(Op::DesktopIdentityEnumerateMonitors);
            r.action(Op::DesktopIdentityStoreMonitor);
            if (!r.flag(Op::DesktopIdentityHasMonitor)) failOp(r, Op::DesktopIdentityFailure, 0.);
        } else if (r.flag(Op::DesktopIdentityIsWindow)) {
            r.action(Op::DesktopIdentityReadPinned);
            if (r.flag(Op::DesktopIdentityHasPinned)) r.action(Op::DesktopIdentityReadPinnedProcess);
            if (r.flag(Op::DesktopIdentityHasPinned) && r.flag(Op::DesktopIdentityPinnedIsWindow) &&
                r.flag(Op::DesktopIdentityPinnedProcessMatches) &&
                r.flag(Op::DesktopIdentityPinnedClassMatches) &&
                r.flag(Op::DesktopIdentityPinnedExeMatches)) {
                r.action(Op::DesktopIdentityStorePinnedWindow);
                r.action(Op::DesktopIdentityStorePinnedProcess);
                r.action(Op::DesktopIdentityValidateRect);
                return true;
            }
            r.action(Op::DesktopIdentityListWindows);
            const int n = int(r.scalar(Op::DesktopIdentityWindowCount));
            for (int idx = 0; idx < n; ++idx) {
                r.action(Op::DesktopIdentitySelectWindow, {double(idx)});
                if (!r.flag(Op::DesktopIdentityMatchesCandidate)) {
                    r.action(Op::DesktopIdentityDropCandidate);
                    continue;
                }
                r.action(Op::DesktopIdentityAppendCandidate);
                if (r.flag(Op::DesktopIdentitySameHandle) && r.flag(Op::DesktopIdentitySameProcess)) {
                    r.action(Op::DesktopIdentityKeepCandidate);
                    r.action(Op::DesktopIdentityDropCandidate);
                    break;
                }
                r.action(Op::DesktopIdentityDropCandidate);
            }
            r.action(Op::DesktopIdentityDropWindows);
            if (r.scalar(Op::DesktopIdentityCandidateCount) != 1.) {
                failOp(r, Op::DesktopIdentityFailure, 1.);
            }
            r.action(Op::DesktopIdentityUniqueCandidate);
            r.action(Op::DesktopIdentityStoreCandidateWindow);
            r.action(Op::DesktopIdentityStoreCandidateProcess);
            r.action(Op::DesktopIdentityDropCandidate);
            r.action(Op::DesktopIdentityDropCandidates);
        } else {
            failOp(r, Op::DesktopIdentityFailure, 2.);
        }
        r.action(Op::DesktopIdentityValidateRect);
        return true;
    case WorkflowMethod::DesktopIdentityMonitor:
        if (r.flag(Op::DesktopIdentityMonitorInfo) && r.flag(Op::DesktopIdentityMonitorNameMatches)) {
            r.action(Op::DesktopIdentityMonitorSelect);
        }
        return true;
    case WorkflowMethod::DesktopIdentityRect:
        if (r.flag(Op::DesktopIdentityRectHasWindow)) {
            r.action(Op::DesktopIdentityRectReadProcess);
            if (!r.flag(Op::DesktopIdentityRectIsWindow) ||
                !r.flag(Op::DesktopIdentityRectProcessMatches) ||
                !r.flag(Op::DesktopIdentityRectClassMatches)) {
                failOp(r, Op::DesktopIdentityFailure, 3.);
            }
            r.action(Op::DesktopIdentityRectClient);
        } else {
            if (!r.flag(Op::DesktopIdentityRectHasMonitor) ||
                !r.flag(Op::DesktopIdentityRectMonitorInfo)) {
                failOp(r, Op::DesktopIdentityFailure, 4.);
            }
            r.action(Op::DesktopIdentityRectMonitor);
        }
        return true;
    case WorkflowMethod::DesktopIdentityForeground:
        out[0] = (r.flag(Op::DesktopIdentityRectHasWindow) && r.flag(Op::DesktopIdentityRectForeground))
                     ? 1.
                     : 0.;
        return true;
    case WorkflowMethod::DesktopIdentityMatch:
        out[0] = (r.flag(Op::DesktopIdentityCandidateExeMatches) &&
                  r.flag(Op::DesktopIdentityCandidateTitleMatches) &&
                  r.flag(Op::DesktopIdentityCandidateClassMatches))
                     ? 1.
                     : 0.;
        return true;

    // DesktopTargets
    case WorkflowMethod::DesktopTargets:
        if (a[0] == 0.) r.action(Op::DesktopTargetsEnumerateMonitors);
        r.action(Op::DesktopTargetsEnumerateWindows);
        return true;
    case WorkflowMethod::DesktopTargetsMonitor:
        if (!r.flag(Op::DesktopTargetsMonitorInfo)) return true;
        r.action(Op::DesktopTargetsMonitorName);
        try {
            r.action(Op::DesktopTargetsMonitorRefresh);
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 6.) throw;
            r.action(Op::ClearException);
            r.action(Op::ClearException);
        }
        r.action(Op::DesktopTargetsAppendMonitor);
        return true;
    case WorkflowMethod::DesktopTargetsWindow:
        r.action(Op::DesktopTargetsWindowProcess);
        if (!r.flag(Op::DesktopTargetsWindowVisible) || r.flag(Op::DesktopTargetsWindowOwned) ||
            r.flag(Op::DesktopTargetsWindowOwnProcess) || r.flag(Op::DesktopTargetsWindowShell) ||
            r.flag(Op::DesktopTargetsWindowExcludedStyle)) {
            return true;
        }
        r.action(Op::DesktopTargetsWindowTitle);
        if (r.flag(Op::DesktopTargetsWindowTitleEmpty)) return true;
        r.action(Op::DesktopTargetsWindowExe);
        if (r.flag(Op::DesktopTargetsWindowExeEmpty)) return true;
        r.action(Op::DesktopTargetsAppendWindow);
        return true;

    // DesktopPhysical
    case WorkflowMethod::PhysicalHook:
        if (r.flag(Op::PhysicalHookAction)) {
            r.action(Op::PhysicalHookRead);
            if (r.scalar(Op::PhysicalHookUsage) < r.scalar(Op::PhysicalHookCapacity)) {
                const bool down = r.flag(Op::PhysicalHookKeyDown) || r.flag(Op::PhysicalHookSysDown);
                if (!r.flag(Op::PhysicalHookInjected)) {
                    r.action(Op::PhysicalHookSetDown, {down ? 1. : 0.});
                    if (down) r.action(Op::PhysicalHookSetPhysicalPress);
                } else if (down) {
                    r.action(Op::PhysicalHookSetInjectedPress);
                }
            }
        }
        r.action(Op::PhysicalHookCallNext);
        return true;
    case WorkflowMethod::PhysicalCreate:
        if (r.flag(Op::PhysicalClaimHook)) failOp(r, Op::PhysicalFailure, 0.);
        r.action(Op::PhysicalCreateThread);
        while (!r.flag(Op::PhysicalReady)) r.action(Op::PhysicalWaitReady);
        if (r.flag(Op::PhysicalFailed)) {
            r.action(Op::PhysicalJoinThread);
            r.action(Op::PhysicalClearActive);
            failOp(r, Op::PhysicalFailure, 1.);
        }
        return true;
    case WorkflowMethod::PhysicalDestroy:
        if (r.flag(Op::PhysicalHasThreadId)) r.action(Op::PhysicalPostQuit);
        if (r.flag(Op::PhysicalThreadJoinable)) r.action(Op::PhysicalJoinThread);
        r.action(Op::PhysicalClearActive);
        return true;
    case WorkflowMethod::PhysicalWorker:
        r.action(Op::PhysicalPeekMessage);
        r.action(Op::PhysicalStoreThreadId);
        for (int i = 0; i < 256; ++i) r.action(Op::PhysicalResetDown, {double(i)});
        for (int i = 0; i < 256; ++i) r.action(Op::PhysicalResetPress, {double(i)});
        for (int i = 0; i < 256; ++i) r.action(Op::PhysicalResetInjected, {double(i)});
        r.action(Op::PhysicalInstallHook);
        r.action(Op::PhysicalStoreFailed);
        r.action(Op::PhysicalStoreReady);
        if (r.flag(Op::PhysicalHasHook)) {
            while (r.scalar(Op::PhysicalGetMessage) > 0.) {
                r.action(Op::PhysicalTranslateMessage);
                r.action(Op::PhysicalDispatchMessage);
            }
            r.action(Op::PhysicalUnhook);
        }
        return true;
    case WorkflowMethod::PhysicalDown:
    case WorkflowMethod::PhysicalHotkey:
        if (a[0] < 0. || a[0] >= 256. || std::isnan(a[0])) return true;
        out = r.call(method == WorkflowMethod::PhysicalDown ? Op::PhysicalReadDown
                                                          : Op::PhysicalReadLaterPress,
                     {a[0]});
        return true;

    // ControllerProtocol
    case WorkflowMethod::ControllerLatency:
        r.action(Op::ControllerLatencyAppend);
        if (r.scalar(Op::ControllerLatencyCount) > 128.) r.action(Op::ControllerLatencyPop);
        r.action(Op::ControllerLatencyCopy);
        if (!r.flag(Op::ControllerLatencyPercentiles)) failOp(r, Op::ControllerProtocolFailure, 0.);
        r.action(Op::ControllerLatencyStore);
        return true;
    case WorkflowMethod::ControllerRecord:
        r.action(Op::ControllerHistoryAppend);
        while (r.scalar(Op::ControllerHistoryCount) > 256.) r.action(Op::ControllerHistoryPop);
        return true;
    case WorkflowMethod::ControllerExchange: {
        r.action(Op::ControllerExchangeClock);
        r.action(Op::ControllerExchangeSequence);
        r.action(Op::ControllerExchangeAllocate);
        r.action(Op::ControllerExchangeHeader);
        r.action(Op::ControllerExchangePayload);
        if (r.flag(Op::ControllerProtocolDryRun)) {
            r.action(Op::ControllerExchangeRecord);
            return true;
        }
        const double status = r.scalar(Op::ControllerExchangeTransport);
        if (status == 1.) {
            r.action(Op::ControllerExchangeLatency);
            return true;
        }
        r.action(Op::ControllerExchangeDisconnected);
        failOp(r, Op::ControllerProtocolFailure, status == -1. ? 1. : 2.);
    }
    case WorkflowMethod::ControllerMouseReport:
        r.action(Op::ControllerMouseAllocate);
        r.action(Op::ControllerMouseEncode);
        r.action(Op::ControllerMouseExchange);
        return true;
    case WorkflowMethod::ControllerKeyboardReport: {
        r.action(Op::ControllerProtocolBeginKeys);
        int cnt = 0;
        while (r.flag(Op::ControllerProtocolHasKey)) {
            if (cnt >= 10) failOp(r, Op::ControllerProtocolFailure, 3.);
            r.action(Op::ControllerKeyboardCopyKey, {double(cnt)});
            cnt += 1;
            r.action(Op::ControllerProtocolNextKey);
        }
        r.action(Op::ControllerKeyboardAllocate);
        if (!r.flag(Op::ControllerKeyboardEncode, {double(cnt)})) {
            failOp(r, Op::ControllerProtocolFailure, 4.);
        }
        r.action(Op::ControllerKeyboardExchange);
        return true;
    }
    case WorkflowMethod::ControllerState:
        r.action(Op::ControllerProtocolBeginKeys);
        while (r.flag(Op::ControllerProtocolHasKey)) {
            r.action(Op::ControllerStateAppendKey);
            r.action(Op::ControllerProtocolNextKey);
        }
        r.action(Op::ControllerStateResult);
        return true;

    // ControllerLifecycle
    case WorkflowMethod::ControllerConnect:
        if (r.flag(Op::ControllerLifecycleConnected)) return true;
        r.action(Op::ControllerLifecycleClose);
        r.action(Op::ControllerConnectValidate);
        try {
            controllerConnectInner(r);
        } catch (const HostError &) {
            r.action(Op::ClearException);
            r.action(Op::ControllerLifecycleClose);
            r.action(Op::RethrowHandled);
            throw;
        }
        return true;
    case WorkflowMethod::ControllerRelease:
        if (r.flag(Op::ControllerLifecycleLocal)) {
            r.action(Op::ControllerReleaseSnapshotKeys);
            const auto states = r.call(Op::ControllerReleaseSnapshotStates);
            r.action(Op::ControllerReleaseBeginKeys);
            while (r.flag(Op::ControllerReleaseHasKey)) {
                controllerReleaseAttempt(r, Op::ControllerReleaseKey);
                r.action(Op::ControllerReleaseNextKey);
            }
            for (int i = 0; i < 8; ++i) {
                if ((int(states[0]) & (1 << i)) != 0) {
                    controllerReleaseAttempt(r, Op::ControllerReleaseModifier, {double(i)});
                }
            }
            for (int i = 0; i < 5; ++i) {
                if ((int(states[1]) & (1 << i)) != 0) {
                    controllerReleaseAttempt(r, Op::ControllerReleaseButton, {double(i)});
                }
            }
        } else {
            r.action(Op::ControllerLifecycleClearHeldState);
            r.action(Op::ControllerLifecycleClearKeys);
            controllerReleaseAttempt(r, Op::ControllerReleaseMouse);
            controllerReleaseAttempt(r, Op::ControllerReleaseKeyboard);
        }
        if (r.flag(Op::ControllerReleaseHasError)) {
            r.action(Op::ControllerReleaseRethrow);
            throw HostError{kHostError};
        }
        return true;
    case WorkflowMethod::ControllerClose:
        if (r.flag(Op::ControllerLifecycleConnected) || r.flag(Op::ControllerLifecycleSocketValid)) {
            try {
                r.action(Op::ControllerLifecycleRelease);
            } catch (const HostError &) {
                r.action(Op::ClearException);
                r.action(Op::ClearException);
            }
        }
        if (r.flag(Op::ControllerLifecycleSocketValid)) r.action(Op::ControllerCloseSocket);
        for (Op op : {Op::ControllerCloseInvalidateSocket, Op::ControllerCloseDisconnected,
                      Op::ControllerCloseCaptureTarget, Op::ControllerCloseTarget,
                      Op::ControllerLifecycleClearHeldState, Op::ControllerLifecycleClearKeys}) {
            r.action(op);
        }
        return true;
    case WorkflowMethod::ControllerProbe:
        if (!r.flag(Op::ControllerLifecycleConnected)) failOp(r, Op::ControllerLifecycleFailure, 1.);
        if (!r.flag(Op::ControllerLifecycleLocal)) r.action(Op::ControllerProbeMove);
        return true;

    // ControllerInput
    case WorkflowMethod::ControllerMove: {
        const auto xy = r.call(Op::ControllerInputCoordinates);
        if (std::abs(xy[0]) > 32767. || std::abs(xy[1]) > 32767.) {
            failOp(r, Op::ControllerInputFailure, 0.);
        }
        if (r.flag(Op::ControllerInputLocal)) {
            r.action(Op::ControllerInputRelativeMouse);
            r.action(Op::ControllerInputSend);
        } else {
            r.action(Op::ControllerInputNetMove);
        }
        return true;
    }
    case WorkflowMethod::ControllerAbsolute: {
        if (!r.flag(Op::ControllerInputLocal)) failOp(r, Op::ControllerInputFailure, 1.);
        const auto sz = r.call(Op::ControllerInputDimensions);
        const auto pt = r.call(Op::ControllerInputCoordinates);
        if (sz[0] < 1. || sz[1] < 1. || pt[0] < 0. || pt[1] < 0. || pt[0] >= sz[0] ||
            pt[1] >= sz[1]) {
            failOp(r, Op::ControllerInputFailure, 2.);
        }
        if (r.flag(Op::ControllerInputHasCaptureTarget)) r.action(Op::ControllerInputCaptureRect);
        else if (r.flag(Op::ControllerInputHasTarget)) r.action(Op::ControllerInputTargetRect);
        else if (r.flag(Op::ControllerInputDryRun)) r.action(Op::ControllerInputImageRect);
        else r.action(Op::ControllerInputForegroundRect);
        r.action(Op::ControllerInputMapPoint);
        if (r.flag(Op::ControllerInputHasTarget) && !r.flag(Op::ControllerInputTargetContainsPoint)) {
            failOp(r, Op::ControllerInputFailure, 3.);
        }
        r.action(r.flag(Op::ControllerInputDryRun) ? Op::ControllerInputUseImageDesktop
                                                   : Op::ControllerInputVirtualDesktop);
        r.action(Op::ControllerInputNormalizePoint);
        r.action(Op::ControllerInputAbsoluteMouse);
        r.action(Op::ControllerInputSend);
        return true;
    }
    case WorkflowMethod::ControllerButton: {
        const int idx = int(r.scalar(Op::ControllerInputButtonIndex));
        if (idx < 0) failOp(r, Op::ControllerInputFailure, 4.);
        const bool down = r.flag(Op::ControllerInputDown);
        if (r.flag(Op::ControllerInputLocal)) {
            if (!down && !r.flag(Op::ControllerInputButtonHeld)) return true;
            r.action(Op::ControllerInputButtonMouse);
            if (idx >= 3) r.action(Op::ControllerInputButtonData);
            if (down) r.action(Op::ControllerInputSetButton);
            r.action(Op::ControllerInputSendReleasing);
            if (!down) r.action(Op::ControllerInputClearButton);
        } else {
            r.action(down ? Op::ControllerInputSetButton : Op::ControllerInputClearButton);
            r.action(idx == 0 ? Op::ControllerInputNetLeft
                              : (idx == 2 ? Op::ControllerInputNetMiddle : Op::ControllerInputNetRight));
        }
        return true;
    }
    case WorkflowMethod::ControllerKey: {
        const int code = int(r.scalar(Op::ControllerInputCode));
        if (code < 1 || code > 255) failOp(r, Op::ControllerInputFailure, 5.);
        const bool modifier = (code >= 0xe0 && code <= 0xe7);
        const bool down = r.flag(Op::ControllerInputDown);
        if (r.flag(Op::ControllerInputLocal)) {
            const bool held =
                r.flag(modifier ? Op::ControllerInputModifierHeld : Op::ControllerInputKeyHeld);
            if (!down && !held) return true;
            r.action(Op::ControllerInputHid);
            if (down) {
                r.action(modifier ? Op::ControllerInputSetModifier : Op::ControllerInputInsertKey);
            }
            r.action(Op::ControllerInputSendReleasing);
            if (!down) {
                r.action(modifier ? Op::ControllerInputClearModifier : Op::ControllerInputEraseKey);
            }
        } else {
            if (modifier) {
                r.action(down ? Op::ControllerInputSetModifier : Op::ControllerInputClearModifier);
            } else if (down) {
                if (r.scalar(Op::ControllerInputKeyCount) >= 10. &&
                    !r.flag(Op::ControllerInputKeyHeld)) {
                    failOp(r, Op::ControllerInputFailure, 6.);
                }
                r.action(Op::ControllerInputInsertKey);
            } else {
                r.action(Op::ControllerInputEraseKey);
            }
            r.action(Op::ControllerInputKeyboardReport);
        }
        return true;
    }
    case WorkflowMethod::ControllerWheel: {
        int steps = int(r.scalar(Op::ControllerInputSteps));
        if (std::abs(int64_t(steps)) > 10000) failOp(r, Op::ControllerInputFailure, 7.);
        if (r.flag(Op::ControllerInputLocal)) {
            r.action(Op::ControllerInputWheelMouse, {double(steps * 120)});
            r.action(Op::ControllerInputSend);
        } else {
            while (steps != 0) {
                const int chunk = std::clamp(steps, -127, 127);
                r.action(Op::ControllerInputNetWheel, {double(chunk)});
                steps -= chunk;
            }
        }
        return true;
    }
    case WorkflowMethod::ControllerLocalSend: {
        if (!r.flag(Op::ControllerLocalConnected)) failOp(r, Op::ControllerLocalFailure, 0.);
        const bool releasing = r.flag(Op::ControllerLocalReleasing);
        bool cancelRunDialog = false;
        if (!releasing && (!r.flag(Op::ControllerLocalDryRun) ||
                           r.flag(Op::ControllerLocalHasEnvironment))) {
            r.action(r.flag(Op::ControllerLocalHasEnvironment) ? Op::ControllerLocalReadProvider
                                                             : Op::ControllerLocalReadSystem);
            r.action(Op::ControllerLocalCopyEnvironment);
            const int modifiers = int(r.scalar(Op::ControllerLocalEnvironmentModifiers));
            const int held = int(r.scalar(Op::ControllerLocalHeldModifiers));
            const int foreign = modifiers & ~held & 0x88;
            if (foreign != 0) {
                r.action(Op::ControllerLocalModifierLabels);
                for (int i = 0; i < 8; ++i) {
                    if ((foreign & (1 << i)) != 0) r.action(Op::ControllerLocalAppendModifier, {double(i)});
                }
                r.action(Op::ControllerLocalForeignModifierError);
                throw HostError{kHostError};
            }
            const bool shell = r.flag(Op::ControllerLocalExplorer);
            r.action(Op::ControllerLocalReadClass);
            const bool runDialog = shell && r.flag(Op::ControllerLocalDialogClass) &&
                                   r.flag(Op::ControllerLocalRunTitle);
            if (runDialog) {
                const int cnt = int(r.scalar(Op::ControllerLocalInputCount));
                cancelRunDialog = (cnt != 0);
                for (int i = 0; i < cnt; ++i) {
                    if (!r.flag(Op::ControllerLocalInputKeyboard, {double(i)}) ||
                        !r.flag(Op::ControllerLocalInputEscape, {double(i)}) ||
                        !r.flag(Op::ControllerLocalInputScanCode, {double(i)})) {
                        cancelRunDialog = false;
                        break;
                    }
                }
            }
            if (r.flag(Op::ControllerLocalOwnWindow) ||
                (shell && !cancelRunDialog && r.flag(Op::ControllerLocalExcludedClass))) {
                r.action(Op::ControllerLocalFocusError, {runDialog ? 1. : 0.});
                throw HostError{kHostError};
            }
            r.action(Op::ControllerLocalDropEnvironmentScope);
        }
        if (r.flag(Op::ControllerLocalHasTarget) && !releasing && !cancelRunDialog) {
            r.action(Op::ControllerLocalTargetRect);
            if (!r.flag(Op::ControllerLocalTargetForeground)) {
                r.action(Op::ControllerLocalTargetError);
                throw HostError{kHostError};
            }
        }
        const int cnt = int(r.scalar(Op::ControllerLocalInputCount));
        for (int i = 0; i < cnt; ++i) {
            if (r.flag(Op::ControllerLocalInputMouse, {double(i)})) {
                r.action(Op::ControllerLocalTagMouse, {double(i)});
            }
            if (r.flag(Op::ControllerLocalInputKeyboard, {double(i)})) {
                r.action(Op::ControllerLocalTagKeyboard, {double(i)});
            }
        }
        if (r.flag(Op::ControllerLocalDryRun)) {
            r.action(Op::ControllerLocalRecord);
            return true;
        }
        r.action(Op::ControllerLocalClock);
        r.action(Op::ControllerLocalSendInputs);
        if (!r.flag(Op::ControllerLocalSendComplete)) failOp(r, Op::ControllerLocalFailure, 1.);
        r.action(Op::ControllerLocalLatency);
        return true;
    }

    // InputControl
    case WorkflowMethod::InputTransmit:
        inputTransmit(r);
        return true;
    case WorkflowMethod::InputSend:
        r.action(Op::Checkpoint);
        r.action(Op::InputTransmitNested);
        return true;
    case WorkflowMethod::InputWorkshopCommand: {
        const int kind = int(r.scalar(Op::InputCommandKind));
        if (kind < 0) failOp(r, Op::InputFailure, 3.);
        if (kind == 0) {
            r.action(Op::InputRelease);
        } else {
            r.action(Op::Checkpoint);
            if (kind == 2 && r.flag(Op::InputCommandDown) && r.flag(Op::InputButtonsEmpty)) {
                r.action(Op::InputSettle);
            }
            r.action(Op::InputTransmitNested);
            if (kind == 3) r.action(Op::InputForgetPosition);
            if (kind == 1) r.action(Op::InputTrackCommandKey);
            else if (kind == 2) r.action(Op::InputTrackCommandButton);
        }
        return true;
    }
    case WorkflowMethod::InputKeyDown: {
        const double code = r.scalar(Op::InputKeyCode);
        r.action(Op::InputSendKey, {code, 1.});
        r.action(Op::InputTrackKey, {code, 1.});
        return true;
    }
    case WorkflowMethod::InputKeyUp:
    case WorkflowMethod::InputButtonUp: {
        const double code =
            (method == WorkflowMethod::InputKeyUp) ? r.scalar(Op::InputKeyCode) : 0.;
        try {
            if (method == WorkflowMethod::InputKeyUp) {
                r.action(Op::InputTransportKey, {code, 0.});
                r.action(Op::InputTrackKey, {code, 0.});
            } else {
                r.action(Op::InputTransportButton, {0.});
                r.action(Op::InputTrackButton, {0.});
            }
        } catch (const HostError &) {
            r.action(Op::InputRelease);
            throw;
        }
        return true;
    }
    case WorkflowMethod::InputKey: {
        const double code = r.scalar(Op::InputKeyCode);
        const bool held = r.flag(Op::InputKeyHeld, {code});
        try {
            r.action(Op::InputKeyDownNested);
            r.action(Op::ExecutionWait, {maximum(0., a[0])});
            if (!held) r.action(Op::InputKeyUpNested);
        } catch (const HostError &) {
            r.action(Op::InputRelease);
            throw;
        }
        return true;
    }
    case WorkflowMethod::InputButtonDown:
        if (!r.flag(Op::InputButtonValid)) failOp(r, Op::InputFailure, 4.);
        if (r.flag(Op::InputButtonsEmpty)) r.action(Op::InputSettle);
        r.action(Op::InputSendButton, {1.});
        r.action(Op::InputTrackButton, {1.});
        return true;
    case WorkflowMethod::InputSettle: {
        const double ready = r.scalar(Op::InputPositionReadyAt);
        if (ready >= 0.) r.action(Op::ExecutionWait, {maximum(0., ready - r.now())});
        return true;
    }
    case WorkflowMethod::InputCounts:
        inputCounts(r, a[0], a[1], a[2] != 0.);
        return true;
    case WorkflowMethod::InputMove: {
        r.action(Op::Checkpoint);
        const auto target = r.call(Op::InputScreenPoint);
        try {
            if (r.flag(Op::InputAbsolute)) {
                r.action(Op::InputSendAbsolute, {target[0], target[1]});
            } else {
                std::array<double, 3> origin{0., 0., 0.};
                if (r.flag(Op::InputButtonsEmpty)) {
                    const double home = r.scalar(Op::InputConfigNumber, {2.});
                    inputCounts(r, -home, -home, false);
                    r.action(Op::ExecutionWait, {r.scalar(Op::InputConfigNumber, {3.})});
                } else {
                    if (!r.flag(Op::InputHasPosition)) failOp(r, Op::InputFailure, 5.);
                    origin = r.call(Op::InputOriginPoint);
                }
                const double x = r.scalar(
                    Op::PixelRound, {(target[0] - origin[0]) * r.scalar(Op::InputConfigNumber, {4.})});
                const double y = r.scalar(
                    Op::PixelRound, {(target[1] - origin[1]) * r.scalar(Op::InputConfigNumber, {5.})});
                r.action(Op::InputCountsNested, {x, y, r.scalar(Op::InputButtonsEmpty)});
            }
            r.action(Op::InputStorePosition);
            r.action(Op::InputSetReadyAt, {r.now() + r.scalar(Op::InputConfigNumber, {6.})});
        } catch (const HostError &) {
            r.action(Op::InputRelease);
            throw;
        }
        return true;
    }
    case WorkflowMethod::InputRelative: {
        try {
            const bool local = r.flag(Op::InputLocal);
            const double x = r.scalar(
                Op::PixelRound, {a[0] * (local ? 1. : r.scalar(Op::InputConfigNumber, {4.}))});
            const double y = r.scalar(
                Op::PixelRound, {a[1] * (local ? 1. : r.scalar(Op::InputConfigNumber, {5.}))});
            r.action(Op::InputCountsNested, {x, y, 0.});
            r.action(Op::InputForgetPosition);
        } catch (const HostError &) {
            r.action(Op::InputRelease);
            throw;
        }
        return true;
    }
    case WorkflowMethod::InputClick: {
        try {
            const bool pt = r.flag(Op::InputHasRequestedPoint);
            if (pt) r.action(Op::InputMoveNested);
            r.action(Op::InputButtonDownNested);
            r.action(Op::ExecutionWait, {maximum(pt ? 0.025 : 0.015, a[0])});
            r.action(Op::InputButtonUpNested);
        } catch (const HostError &) {
            r.action(Op::InputRelease);
            throw;
        }
        return true;
    }
    case WorkflowMethod::InputScroll:
        if (r.flag(Op::InputHasRequestedPoint)) r.action(Op::InputMoveNested);
        r.action(Op::InputSettle);
        r.action(Op::InputSendWheel, {a[0]});
        return true;
    case WorkflowMethod::InputSwipe:
        if (!std::isfinite(a[0]) || a[0] < 0. || a[0] > 60000.) failOp(r, Op::InputFailure, 6.);
        try {
            r.action(Op::InputMoveNested);
            r.action(Op::InputButtonDownNested);
            const double steps = maximum(1., r.scalar(Op::PixelRound, {a[0] / 10.}));
            for (int i = 1; i <= int(steps); ++i) {
                r.action(Op::InputMoveInterpolated, {double(i) / steps});
                r.action(Op::ExecutionWait, {a[0] / steps / 1000.});
            }
            r.action(Op::InputButtonUpNested);
            r.action(Op::ExecutionWait, {maximum(0., a[1])});
        } catch (const HostError &) {
            r.action(Op::InputRelease);
            throw;
        }
        return true;
    case WorkflowMethod::InputText: {
        const int n = int(r.scalar(Op::InputTextLength));
        for (int i = 0; i < n; ++i) r.action(Op::InputPrepareStroke, {double(i)});
        try {
            for (int i = 0; i < n; ++i) {
                const bool shift = r.flag(Op::InputLoadStroke, {double(i)});
                const bool held = r.flag(Op::InputKeyHeld, {225.});
                if (shift) r.action(Op::InputShiftDown);
                r.action(Op::InputStroke);
                if (shift && !held) r.action(Op::InputShiftUp);
            }
        } catch (const HostError &) {
            r.action(Op::InputRelease);
            throw;
        }
        return true;
    }
    case WorkflowMethod::InputScreenPoint: {
        const auto raw = r.call(Op::InputRawSize);
        const auto pt = r.call(Op::InputRequestedPoint);
        const auto output = r.call(Op::InputOutputSize);
        if (raw[0] <= 0. || raw[1] <= 0. || pt[0] < 0. || pt[1] < 0. || pt[0] >= output[0] ||
            pt[1] >= output[1] || !std::isfinite(pt[0]) || !std::isfinite(pt[1])) {
            failOp(r, Op::InputFailure, 7.);
        }
        const double cn = r.scalar(Op::InputCropCount);
        if (cn != 0.) {
            if (cn != 4.) failOp(r, Op::InputFailure, 8.);
            r.action(Op::InputLoadCrop);
            if (!r.flag(Op::InputCropValid)) failOp(r, Op::InputFailure, 9.);
        }
        const auto desktop = r.call(Op::InputDesktopSize);
        if (desktop[0] <= 0. || desktop[1] <= 0.) failOp(r, Op::InputFailure, 10.);
        const auto crop = r.call(Op::InputCropGeometry);
        const auto sz = r.call(Op::InputCropSize);
        out[0] = (std::min)(
            desktop[0] - 1.,
            r.scalar(Op::PixelRound, {(crop[0] + pt[0] * sz[0] / output[0]) * desktop[0] / raw[0]}));
        out[1] = (std::min)(
            desktop[1] - 1.,
            r.scalar(Op::PixelRound, {(crop[1] + pt[1] * sz[1] / output[1]) * desktop[1] / raw[1]}));
        return true;
    }

    // BackendLifecycle
    case WorkflowMethod::BackendCreate:
        if (r.flag(Op::BackendCreateWsa)) failOp(r, Op::BackendLifecycleFailure, 0.);
        r.action(Op::BackendCreateToken);
        if (r.flag(Op::BackendCreateCompatibility)) {
            r.action(Op::BackendCreateMappingName);
            r.action(Op::BackendCreateMapping);
            if (!r.flag(Op::BackendLifecycleHasMapping)) failOp(r, Op::BackendLifecycleFailure, 1.);
            r.action(Op::BackendCreateMapView);
            if (!r.flag(Op::BackendLifecycleHasMapped)) failOp(r, Op::BackendLifecycleFailure, 2.);
            r.action(Op::BackendCreateSocket);
            r.action(Op::BackendCreateAddress);
            if (!r.flag(Op::BackendLifecycleHasSocket) || !r.flag(Op::BackendCreateBind) ||
                !r.flag(Op::BackendCreateListen)) {
                failOp(r, Op::BackendLifecycleFailure, 3.);
            }
            r.action(Op::BackendCreateSocketName);
            r.action(Op::BackendCreatePort);
            r.action(Op::BackendCreateServerThread);
        }
        r.action(Op::BackendCreateMonitorThread);
        return true;
    case WorkflowMethod::BackendDestroy:
        r.action(Op::BackendDestroySetExit);
        if (r.flag(Op::BackendLifecycleHasSocket)) r.action(Op::BackendDestroyShutdown);
        if (r.flag(Op::BackendDestroyServerJoinable)) r.action(Op::BackendDestroyJoinServer);
        if (r.flag(Op::BackendDestroyMonitorJoinable)) r.action(Op::BackendDestroyJoinMonitor);
        r.action(Op::BackendLifecycleStop);
        if (r.flag(Op::BackendLifecycleHasSocket)) r.action(Op::BackendDestroyCloseSocket);
        if (r.flag(Op::BackendLifecycleHasMapped)) r.action(Op::BackendDestroyUnmap);
        if (r.flag(Op::BackendLifecycleHasMapping)) r.action(Op::BackendDestroyCloseMapping);
        r.action(Op::BackendDestroyWsa);
        return true;
    case WorkflowMethod::BackendStart:
        r.action(Op::BackendLifecycleStop);
        r.action(Op::BackendStartCopyConfig);
        if (r.flag(Op::BackendStartSimulation)) r.action(Op::BackendStartForceDryRun);
        r.action(Op::BackendStartValidateCapture);
        r.action(Op::BackendStartValidateBox);
        r.action(Op::BackendStartStoreSimulation);
        try {
            backendStartInner(r);
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 6.) throw;
            r.action(Op::ClearException);
            r.action(Op::BackendDropTempFrame);
            r.action(Op::BackendStartStoreError);
            r.action(Op::BackendLifecycleStop);
            r.action(Op::RethrowHandled);
            throw;
        }
        return true;
    case WorkflowMethod::BackendConfigMatches:
        r.action(Op::BackendMatchCopyConfig);
        if (r.flag(Op::BackendMatchSimulation)) r.action(Op::BackendMatchForceDryRun);
        out[0] = (r.flag(Op::BackendMatchRunning) && r.flag(Op::BackendMatchEqualConfig)) ? 1. : 0.;
        return true;
    case WorkflowMethod::BackendStop:
        r.action(Op::BackendStopDisarm);
        r.action(Op::BackendStopRunning);
        r.action(Op::BackendStopResetRecovery);
        if (r.flag(Op::BackendStopHasBox)) r.action(Op::BackendStopCloseBox);
        r.action(Op::BackendStopDropBox);
        r.action(Op::BackendStopDropPhysicalKeys);
        if (r.flag(Op::BackendStopHasCapture)) r.action(Op::BackendStopCapture);
        r.action(Op::BackendStopDropCapture);
        r.action(Op::BackendStopDropSimulated);
        return true;

    // BackendFrames
    case WorkflowMethod::BackendFrame:
        if (r.flag(Op::BackendFrameHasCapture) && r.flag(Op::BackendFrameCaptureRecovering)) {
            return true;
        }
        r.action(Op::BackendFrameReadRaw);
        if (!r.flag(Op::BackendFramePresent) || !r.flag(Op::BackendFrameFresh)) {
            r.action(Op::BackendFrameClear);
            return true;
        }
        r.action(Op::BackendFrameResetRecovery);
        return true;
    case WorkflowMethod::BackendRawFrame:
        if (!r.flag(Op::BackendFrameRunning)) return true;
        if (r.flag(Op::BackendFrameSimulation) && r.flag(Op::BackendFrameHasSimulated)) {
            r.action(Op::BackendFrameCloneSimulated);
            r.action(Op::BackendFrameStampSimulated);
            r.action(Op::BackendFrameSequenceSimulated);
            r.action(Op::BackendFrameStoreSimulated);
        } else if (r.flag(Op::BackendFrameHasCapture)) {
            r.action(Op::BackendFrameCaptureLatest);
        }
        return true;
    case WorkflowMethod::BackendRecoverCapture:
        if (!r.flag(Op::BackendFrameHasCapture) || r.flag(Op::BackendFrameCaptureStopped)) {
            if (r.flag(Op::BackendFrameHasCapture)) r.action(Op::BackendRecoveryCaptureError);
            r.action(Op::BackendRecoveryDisarmFailed);
            return true;
        }
        if (!r.flag(Op::BackendRecoveryStarted)) r.action(Op::BackendRecoveryBegin);
        if (r.flag(Op::BackendRecoveryExpired)) {
            r.action(Op::BackendRecoveryDisarmTimeout);
            return true;
        }
        try {
            r.action(Op::BackendFrameBoxState);
            if (!r.flag(Op::BackendRecoveryKeysEmpty) ||
                r.scalar(Op::BackendRecoveryModifiers) != 0. ||
                r.scalar(Op::BackendRecoveryButtons) != 0.) {
                r.action(Op::BackendFrameBoxRelease);
            }
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 6.) throw;
            r.action(Op::ClearException);
            r.action(Op::BackendFrameDropBoxState);
            r.action(Op::BackendRecoveryDisarmInputError);
            r.action(Op::ClearException);
            return true;
        }
        r.action(Op::BackendFrameDropBoxState);
        out[0] = 1.;
        return true;
    case WorkflowMethod::BackendDisarmFault:
        r.action(Op::BackendFrameReadRaw);
        if (r.flag(Op::BackendFrameHasBox)) r.action(Op::BackendFrameBoxState);
        if (r.flag(Op::BackendFaultEmpty)) {
            r.action(Op::BackendFaultRecord);
            r.action(Op::BackendFaultSetError);
        }
        r.action(Op::BackendFaultDisarm);
        if (r.flag(Op::BackendFrameHasBox)) {
            try {
                r.action(Op::BackendFrameBoxRelease);
            } catch (const HostError &) {
                if (r.scalar(Op::ExceptionKind) != 6.) throw;
                r.action(Op::ClearException);
                r.action(Op::BackendFaultReleaseError);
                r.action(Op::ClearException);
            }
        }
        return true;
    case WorkflowMethod::BackendPreview:
        r.action(Op::BackendFrameLock);
        r.action(Op::BackendFrameReadFresh);
        r.action(Op::BackendFrameUnlock);
        if (!r.flag(Op::BackendFramePresent) || r.flag(Op::BackendPreviewSameSequence)) return true;
        r.action(Op::BackendPreviewStoreSequence);
        r.action(Op::BackendPreviewConvert);
        return true;
    case WorkflowMethod::BackendSnapshot:
        r.action(Op::BackendFrameReadFresh);
        if (r.flag(Op::BackendFrameHasCapture)) r.action(Op::BackendSnapshotActual);
        if (r.flag(Op::BackendFrameHasCapture) && !r.flag(Op::BackendFramePresent)) {
            const bool rec = r.flag(Op::BackendFrameRunning) &&
                             !r.flag(Op::BackendFrameCaptureStopped) &&
                             !r.flag(Op::BackendSnapshotRecoveryTimedOut);
            r.action(Op::BackendSnapshotSetRecovering, {rec ? 1. : 0.});
            if (rec && r.flag(Op::BackendSnapshotRecoveryReasonEmpty)) {
                r.action(Op::BackendSnapshotSetRecoveryReason);
            }
        }
        r.action(Op::BackendSnapshotRecoveryElapsed);
        if (r.flag(Op::BackendFrameSimulation) && r.flag(Op::BackendFramePresent)) {
            r.action(Op::BackendSnapshotSimulated);
        }
        r.action(r.flag(Op::BackendFrameHasCapture) ? Op::BackendSnapshotCaptureFps
                                                    : Op::BackendSnapshotDefaultFps);
        r.action(r.flag(Op::BackendFrameHasBox) ? Op::BackendFrameBoxState
                                                : Op::BackendSnapshotDisconnectedBox);
        r.action(Op::BackendSnapshotResult);
        return true;

    // BackendControl
    case WorkflowMethod::BackendArm: {
        const bool enabled = r.flag(Op::BackendControlEnabled);
        if (enabled) {
            r.action(Op::BackendControlReadFrame);
            const bool ready = r.flag(Op::BackendControlFramePresent) &&
                               r.flag(Op::BackendControlHasBox) &&
                               r.flag(Op::BackendControlBoxConnected);
            r.action(Op::BackendControlDropFrame);
            if (!ready) failOp(r, Op::BackendControlFailure, 0.);
            if (!r.flag(Op::BackendControlBoxKeyboard)) {
                r.action(Op::BackendControlCapabilityError);
                throw HostError{kHostError};
            }
            r.action(Op::BackendControlHeartbeatNow);
            r.action(Op::BackendControlResetRecovery);
            r.action(Op::BackendControlClearError);
            r.action(Op::BackendControlClearFault);
        }
        r.action(Op::BackendControlSetArmed, {enabled ? 1. : 0.});
        if (!enabled && r.flag(Op::BackendControlHasBox)) r.action(Op::BackendControlRelease);
        return true;
    }
    case WorkflowMethod::BackendHeartbeat:
        if (!r.flag(Op::BackendControlArmed)) return true;
        r.action(Op::BackendControlHeartbeatNow);
        out[0] = 1.;
        return true;
    case WorkflowMethod::BackendResumeTaskHeartbeat: {
        if (!r.flag(Op::HeartbeatRecoveryAllowed) || r.flag(Op::BackendControlArmed) ||
            r.scalar(Op::HeartbeatRecoveryAgeMs) > 10000. || r.flag(Op::HeartbeatRecoveryLimited) ||
            !r.flag(Op::BackendControlHasBox) || !r.flag(Op::BackendControlBoxConnected) ||
            !r.flag(Op::BackendControlBoxKeyboard)) {
            return true;
        }
        r.action(Op::BackendControlReadFrame);
        const bool fresh = r.flag(Op::BackendControlFramePresent);
        r.action(Op::BackendControlDropFrame);
        if (!fresh) return true;
        r.action(Op::CommitHeartbeatRecovery);
        out[0] = 1.;
        return true;
    }
    case WorkflowMethod::BackendTestMove:
        if (!r.flag(Op::BackendControlHasBox) || !r.flag(Op::BackendControlBoxConnected)) {
            failOp(r, Op::BackendControlFailure, 1.);
        }
        r.action(r.flag(Op::BackendControlLocal) ? Op::BackendControlLocalTestCounts
                                                 : Op::BackendControlNetTestCounts);
        try {
            r.action(Op::BackendControlMove);
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 6.) throw;
            r.action(Op::ClearException);
            r.action(Op::BackendControlSaveMoveError);
            r.action(Op::BackendControlSetArmed, {0.});
            r.action(Op::BackendControlMoveError);
            try {
                r.action(Op::BackendControlRelease);
            } catch (const HostError &) {
                r.action(Op::ClearException);
                r.action(Op::ClearException);
            }
            r.action(Op::BackendControlRethrowMoveError);
            throw;
        }
        r.action(Op::BackendControlMoveResult);
        return true;
    case WorkflowMethod::BackendPhysicalDown:
        out = r.call(r.flag(Op::BackendControlHasPhysicalKeys) ? Op::BackendControlPhysicalDown
                                                               : Op::BackendControlAsyncDown);
        return true;
    case WorkflowMethod::BackendPhysicalHotkey:
        if (!r.flag(Op::BackendControlHasPhysicalKeys)) {
            out[0] = 1.;
            return true;
        }
        out = r.call(Op::BackendControlPhysicalHotkey);
        return true;

    // BackendMonitor
    case WorkflowMethod::BackendMonitor:
        while (!r.flag(Op::BackendMonitorExit)) {
            r.action(Op::BackendMonitorSleep);
            r.action(Op::BackendMonitorLock);
            if (!r.flag(Op::BackendMonitorArmed)) {
                r.action(Op::BackendMonitorUnlock);
                continue;
            }
            if (!r.flag(Op::BackendMonitorHasBox) || !r.flag(Op::BackendMonitorBoxConnected)) {
                r.action(Op::BackendMonitorDisarmBox);
            } else if (r.flag(Op::BackendMonitorHeartbeatExpired)) {
                r.action(Op::BackendMonitorDisarmHeartbeat);
            } else if (!r.flag(Op::BackendMonitorFreshFrame)) {
                r.action(Op::BackendMonitorRecover);
            }
            r.action(Op::BackendMonitorUnlock);
        }
        return true;

    // BackendDispatch
    case WorkflowMethod::BackendDispatch: {
        if (!r.flag(Op::BackendRpcAuthenticated)) failOp(r, Op::BackendRpcFailure, 0.);
        const int cmd = int(r.scalar(Op::BackendRpcCommand));
        if (cmd == 0) {
            r.action(Op::BackendRpcHeartbeat);
            r.action(Op::BackendRpcSnapshot);
            return true;
        }
        if (cmd == 1 || cmd == 2) {
            r.action(Op::BackendRpcSnapshot);
            return true;
        }
        if (cmd == 3) {
            r.action(Op::BackendRpcReadFrame);
            if (!r.flag(Op::BackendRpcFramePresent)) {
                r.action(Op::BackendRpcFrameUnavailable);
                return true;
            }
            if (!r.flag(Op::BackendRpcFrameFitsMapping)) failOp(r, Op::BackendRpcFailure, 1.);
            r.action(Op::BackendRpcCopyFrame);
            r.action(Op::BackendRpcFrameResult);
            return true;
        }
        if (cmd == 4) {
            if (r.flag(Op::BackendRpcHasBox)) r.action(Op::BackendRpcRelease);
            return true;
        }
        if (cmd == 5) {
            if (!r.flag(Op::BackendRpcHasBox)) failOp(r, Op::BackendRpcFailure, 2.);
            r.action(Op::BackendRpcProbe);
            r.action(Op::BackendRpcSnapshot);
            return true;
        }
        if ((cmd == 6 || cmd == 7) && !r.flag(Op::BackendRpcDown)) {
            if (r.flag(Op::BackendRpcHasBox) && r.flag(Op::BackendRpcBoxConnected)) {
                r.action(cmd == 6 ? Op::BackendRpcKeyUp : Op::BackendRpcButtonUp);
            }
            if (r.flag(Op::BackendRpcHasBox)) r.action(Op::BackendRpcBoxState);
            return true;
        }
        if (r.flag(Op::BackendRpcArmed) &&
            (!r.flag(Op::BackendRpcHasBox) || !r.flag(Op::BackendRpcBoxConnected))) {
            r.action(Op::BackendRpcDisarmBox);
        } else if (r.flag(Op::BackendRpcArmed) && !r.flag(Op::BackendRpcFreshFrame) &&
                   r.flag(Op::BackendRpcRecoverFrame)) {
            r.action(Op::BackendRpcWaitFrame);
            throw HostError{kHostError};
        }
        if (!r.flag(Op::BackendRpcArmed)) {
            r.action(Op::BackendRpcPausedError);
            throw HostError{kHostError};
        }
        try {
            const Op op = (cmd == 8)
                              ? Op::BackendRpcMove
                              : (cmd == 9
                                     ? Op::BackendRpcAbsolute
                                     : (cmd == 7
                                            ? Op::BackendRpcButton
                                            : (cmd == 6 ? Op::BackendRpcKey
                                                        : (cmd == 10 ? Op::BackendRpcWheel
                                                                     : Op::BackendRpcUnknownCommand))));
            r.action(op);
        } catch (const HostError &) {
            if (r.flag(Op::BackendRpcErrorIsLocalBlocked)) {
                r.action(Op::ClearException);
                r.action(Op::BackendRpcRelease);
                r.action(Op::RethrowHandled);
                throw;
            }
            if (r.scalar(Op::ExceptionKind) != 6.) throw;
            r.action(Op::ClearException);
            if (r.flag(Op::BackendRpcLocalProtocol)) r.action(Op::BackendRpcDisarmLocalError);
            else if (!r.flag(Op::BackendRpcBoxConnected)) r.action(Op::BackendRpcDisarmTransportError);
            r.action(Op::RethrowHandled);
            throw;
        }
        r.action(Op::BackendRpcBoxState);
        return true;
    }

    // BackendServe
    case WorkflowMethod::BackendServeParseLine:
        backendParseLine(r);
        return true;
    case WorkflowMethod::BackendServe:
        while (!r.flag(Op::BackendServeExit)) {
            if (!r.flag(Op::BackendServeReadable)) continue;
            r.action(Op::BackendServeAccept);
            if (!r.flag(Op::BackendServeClientValid)) continue;
            r.action(Op::BackendServeReceiveTimeout);
            r.action(Op::BackendServeSendTimeout);
            r.action(Op::BackendServeNoDelay);
            while (!r.flag(Op::BackendServeExit)) {
                const int rec = int(r.scalar(Op::BackendServeReceive));
                if (rec == 0) break;
                if (rec < 0) {
                    if (r.flag(Op::BackendServeTimedOut)) continue;
                    break;
                }
                r.action(Op::BackendServeAppendBuffer);
                if (r.scalar(Op::BackendServeBufferSize) > 65536.) break;
                for (;;) {
                    const double nl = r.scalar(Op::BackendServeNewline);
                    if (nl < 0.) break;
                    r.action(Op::BackendServeReadLine, {nl});
                    r.action(Op::BackendServeRemoveLine, {nl});
                    backendParseLine(r);
                    r.action(Op::BackendServeEncodeReply);
                    r.action(Op::BackendServeResetSent);
                    while (r.flag(Op::BackendServeHasUnsent)) {
                        const double cnt = r.scalar(Op::BackendServeSend);
                        if (cnt <= 0.) break;
                        r.action(Op::BackendServeAdvanceSent, {cnt});
                    }
                    if (!r.flag(Op::BackendServeSendComplete)) {
                        r.action(Op::BackendServeShutdownClient);
                        r.action(Op::BackendServeDropLineScope);
                        break;
                    }
                    r.action(Op::BackendServeDropLineScope);
                }
            }
            r.action(Op::BackendServeCloseClient);
            try {
                r.action(Op::BackendServeDisarm);
            } catch (const HostError &) {
                r.action(Op::ClearException);
                r.action(Op::ClearException);
            }
            r.action(Op::BackendServeDropBuffer);
        }
        return true;
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
