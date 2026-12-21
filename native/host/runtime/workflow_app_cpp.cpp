#include "workflow_cpp_common.hpp"
#include "kmbox_timing_limits.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

[[noreturn]] void failOp(const WorkflowRunner &r, Op op, double code) {
    r.action(op, {code});
    throw HostError{kHostError};
}

double configNumber(const WorkflowRunner &r, int field) {
    return r.scalar(Op::CommonConfigNumber, {double(field)});
}

double configInteger(const WorkflowRunner &r, int field) {
    return r.scalar(Op::CommonConfigInteger, {double(field)});
}

void profileSections(const WorkflowRunner &r, const std::function<void()> &group) {
    for (int section = 0; section < 2; ++section) {
        r.action(Op::ProfileSelectSection, {double(section)});
        const int n = int(r.scalar(Op::ProfileGroupCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::ProfileLoadGroup, {double(i)});
            group();
        }
    }
}

void xmlBegin(const WorkflowRunner &r, double tag) { r.action(Op::ScheduleXmlBegin, {tag}); }
void xmlEnd(const WorkflowRunner &r) { r.action(Op::ScheduleXmlEnd); }
void xmlText(const WorkflowRunner &r, double tag, double source, double value) {
    r.action(Op::ScheduleXmlText, {tag, source, value});
}

void scheduleXml(const WorkflowRunner &r) {
    r.action(Op::ScheduleReadTaskCatalogue);
    bool found = false;
    const int nativeCount = int(r.scalar(Op::ScheduleNativeTaskCount));
    for (int i = 0; i < nativeCount; ++i) {
        r.action(Op::ScheduleLoadNativeTask, {double(i)});
        if (r.flag(Op::ScheduleEntryMatches) && !r.flag(Op::ScheduleEntryTrigger)) {
            found = true;
        }
    }
    r.action(Op::ScheduleReadScriptCatalogue);
    const int scriptCount = int(r.scalar(Op::ScheduleScriptTaskCount));
    for (int i = 0; i < scriptCount; ++i) {
        r.action(Op::ScheduleLoadScriptTask, {double(i)});
        if (r.flag(Op::ScheduleEntryMatches) && !r.flag(Op::ScheduleEntryTrigger) &&
            r.flag(Op::ScheduleEntrySupported)) {
            found = true;
        }
    }
    if (!found) {
        failOp(r, Op::ScheduleFailure, 7.);
    }
    const int kind = int(r.scalar(Op::ScheduleKind));
    if (kind < 0) {
        failOp(r, Op::ScheduleFailure, 8.);
    }
    r.action(Op::ScheduleParseStart);
    if (!r.flag(Op::ScheduleStartValid)) {
        failOp(r, Op::ScheduleFailure, 9.);
    }
    const double interval =
        r.scalar(Op::ScheduleReadNumber, {0., 1., 1., kind == 5 ? 744. : 365.});
    const double weekday = r.scalar(Op::ScheduleReadNumber, {1., 1., 1., 7.});
    const double monthday = r.scalar(Op::ScheduleReadNumber, {2., 1., 1., 31.});
    const double limit = r.scalar(Op::ScheduleReadNumber, {3., 0., 0., 168.});
    r.action(Op::ScheduleCreateXmlWriter);
    r.action(Op::ScheduleXmlDocument);
    xmlBegin(r, 0.);
    r.action(Op::ScheduleXmlNamespace);
    r.action(Op::ScheduleXmlAttribute, {0.});
    xmlBegin(r, 1.);
    xmlText(r, 2., 0., 0.);
    xmlText(r, 3., 1., 0.);
    xmlEnd(r);
    xmlBegin(r, 4.);
    xmlBegin(r, (kind == 0 || kind == 5) ? 5. : 6.);
    if (kind == 5) {
        xmlBegin(r, 7.);
        xmlText(r, 8., 2., interval);
        xmlText(r, 9., 3., 0.);
        xmlEnd(r);
    }
    xmlText(r, 10., 4., 0.);
    xmlText(r, 11., 5., 0.);
    if (kind == 1 || kind == 4) {
        xmlBegin(r, 12.);
        xmlText(r, 13., 6., kind == 4 ? interval : 1.);
        xmlEnd(r);
    } else if (kind == 2) {
        xmlBegin(r, 14.);
        xmlText(r, 15., 6., 1.);
        xmlBegin(r, 16.);
        r.action(Op::ScheduleXmlWeekday, {weekday - 1.});
        xmlEnd(r);
        xmlEnd(r);
    } else if (kind == 3) {
        xmlBegin(r, 17.);
        xmlBegin(r, 18.);
        xmlText(r, 19., 6., monthday);
        xmlEnd(r);
        xmlBegin(r, 20.);
        for (int month = 0; month < 12; ++month) {
            r.action(Op::ScheduleXmlMonth, {double(month)});
        }
        xmlEnd(r);
        xmlEnd(r);
    }
    xmlEnd(r);
    xmlEnd(r);
    xmlBegin(r, 21.);
    xmlBegin(r, 22.);
    r.action(Op::ScheduleXmlAttribute, {1.});
    xmlText(r, 23., 7., 0.);
    xmlText(r, 24., 8., 0.);
    xmlText(r, 25., 9., 0.);
    xmlEnd(r);
    xmlEnd(r);
    xmlBegin(r, 26.);
    for (const auto &[tag, source, value] : std::array<std::array<double, 3>, 11>{
             {{27., 10., 0.}, {28., 3., 0.}, {29., 3., 0.}, {30., 3., 0.},
              {31., 5., 0.},  {32., 3., 0.}, {33., 5., 0.}, {11., 11., 0.},
              {34., 3., 0.},  {35., 12., 0.}, {36., 6., 7.}}}) {
        xmlText(r, tag, source, value);
    }
    xmlEnd(r);
    r.action(Op::ScheduleBuildArguments, {limit * 3600.});
    if (r.flag(Op::ScheduleExitAfter)) {
        r.action(Op::ScheduleAppendExitArgument);
    }
    const int argCount = int(r.scalar(Op::ScheduleArgumentCount));
    for (int i = 0; i < argCount; ++i) {
        r.action(Op::ScheduleQuoteArgument, {double(i)});
    }
    xmlBegin(r, 37.);
    r.action(Op::ScheduleXmlAttribute, {2.});
    xmlBegin(r, 38.);
    xmlText(r, 39., 13., 0.);
    xmlText(r, 40., 14., 0.);
    xmlText(r, 41., 15., 0.);
    xmlEnd(r);
    xmlEnd(r);
    xmlEnd(r);
    r.action(Op::ScheduleXmlDocumentEnd);
}

void scriptRpc(const WorkflowRunner &r) {
    switch (int(r.scalar(Op::ScriptRpcKind))) {
    case 0:
        r.action(Op::ScriptRefreshFrame);
        if (r.flag(Op::ScriptFrameEmpty)) {
            r.action(Op::ScriptReturnUnavailableFrame);
            return;
        }
        if (!r.flag(Op::ScriptFrameBgr) ||
            r.scalar(Op::ScriptFrameBytes) > 64. * 1024. * 1024.) {
            failOp(r, Op::ScriptFailure, 6.);
        }
        if (!r.flag(Op::ScriptFrameContinuous)) {
            r.action(Op::ScriptCloneFrame);
        }
        r.action(Op::ScriptCopyMappedFrame);
        r.action(Op::ScriptReturnFrame);
        break;
    case 1:
        r.action(Op::ScriptReportProgress);
        break;
    case 2:
        if (r.flag(Op::ScriptHasInfo)) {
            r.action(Op::ScriptReportInfo);
        }
        break;
    case 3: {
        r.action(Op::ScriptReadInputAction);
        if (r.flag(Op::ScriptHasProgress)) {
            r.action(Op::ScriptReportInputAction);
        }
        r.action(Op::ScriptReadInputPoint);
        const auto point = r.call(Op::ScriptInputPoint);
        const bool positioned = point[0] >= 0. && point[1] >= 0.;
        r.action(Op::ScriptReadInputKey);
        switch (int(r.scalar(Op::ScriptInputKind))) {
        case 0:
            r.action(Op::ScriptInputMove);
            break;
        case 1:
            r.action(Op::ScriptInputClick, {positioned ? 1. : 0.});
            break;
        case 2:
            if (positioned) {
                r.action(Op::ScriptInputMove);
            }
            r.action(Op::ScriptInputMouseDown);
            break;
        case 3:
            r.action(Op::ScriptInputMouseUp);
            break;
        case 4:
            r.action(Op::ScriptInputKeyDown);
            break;
        case 5:
            r.action(Op::ScriptInputKeyUp);
            break;
        case 6:
            r.action(Op::ScriptInputKey);
            break;
        case 7:
            r.action(Op::ScriptInputScroll, {positioned ? 1. : 0.});
            break;
        case 8:
            r.action(Op::ScriptInputSwipe);
            break;
        case 9:
            r.action(Op::ScriptInputText);
            break;
        default:
            failOp(r, Op::ScriptFailure, 7.);
        }
        r.action(Op::ScriptReadInputState);
        if (r.flag(Op::ScriptInputBoxHasKeys)) {
            r.action(Op::ScriptReturnBoxState);
        } else {
            r.action(Op::ScriptReturnInputState);
        }
        break;
    }
    case 4:
        if (!r.flag(Op::ScriptHasBuiltin)) {
            failOp(r, Op::ScriptFailure, 8.);
        }
        r.action(Op::ScriptReadBuiltinTask);
        r.action(Op::ScriptCreateBuiltinScope);
        r.action(Op::ScriptInvokeBuiltin);
        break;
    case 6:
        r.action(Op::ScriptActivityOcr);
        break;
    default:
        r.action(Op::ScriptForwardInputRequest);
        break;
    }
}

void scriptReceive(const WorkflowRunner &r) {
    for (;;) {
        r.action(Op::Checkpoint);
        if (r.flag(Op::ScriptHasEnabledPredicate) && !r.flag(Op::ScriptEnabled)) {
            failOp(r, Op::ScriptFailure, 9.);
        }
        r.action(Op::ScriptReadStderr);
        r.action(Op::ScriptTrimStderr, {65536.});
        r.action(Op::ScriptReadStdout);
        if (r.scalar(Op::ScriptBufferBytes) > 16. * 1024. * 1024.) {
            failOp(r, Op::ScriptFailure, 10.);
        }
        while (r.flag(Op::ScriptBufferHasLine)) {
            r.action(Op::ScriptParseLine);
            r.action(Op::ScriptConsumeLine);
            if (r.flag(Op::ScriptMessageRpc)) {
                try {
                    r.action(Op::ScriptInvokeRpc);
                    r.action(Op::ScriptWriteRpcSuccess);
                } catch (const HostError &) {
                    const int kind = int(r.scalar(Op::ExceptionKind));
                    if (kind == 1 || kind == 7) {
                        throw;
                    }
                    r.action(Op::ClearException);
                    r.action(Op::ScriptWriteRpcError);
                }
            } else if (!r.flag(Op::ScriptMessageEmpty)) {
                r.action(Op::ScriptReturnMessage);
                return;
            }
        }
        if (!r.flag(Op::ScriptProcessRunning)) {
            failOp(r, Op::ScriptFailure, 11.);
        }
        r.action(Op::ScriptWaitReadyRead, {15.});
    }
}

void scriptStart(const WorkflowRunner &r) {
    if (r.flag(Op::ScriptProcessRunning)) {
        return;
    }
    r.action(Op::ScriptResolveRuntime);
    if (r.flag(Op::ScriptPythonEmpty)) {
        failOp(r, Op::ScriptFailure, 12.);
    }
    r.action(Op::ScriptCreateMappingName);
    r.action(Op::ScriptCreateMapping);
    if (!r.flag(Op::ScriptMappingPresent)) {
        failOp(r, Op::ScriptFailure, 13.);
    }
    r.action(Op::ScriptMapImage);
    if (!r.flag(Op::ScriptMappedPresent)) {
        failOp(r, Op::ScriptFailure, 14.);
    }
    r.action(Op::ScriptSetEnvironment);
    r.action(Op::ScriptSetWorkingDirectory);
    r.action(Op::ScriptStartWorker);
    if (!r.flag(Op::ScriptWaitStarted, {10000.})) {
        failOp(r, Op::ScriptFailure, 15.);
    }
    r.action(Op::ScriptReceiveNested);
    if (!r.flag(Op::ScriptReplyReady)) {
        failOp(r, Op::ScriptFailure, 16.);
    }
}

void workshopRpc(const WorkflowRunner &r) {
    const int kind = int(r.scalar(Op::WorkshopRequestKind));
    if (kind == 0) {
        r.action(Op::WorkshopCountFrameRequest);
        r.action(Op::WorkshopRefreshObservation);
        r.action(Op::WorkshopReadFrameImage);
        if (r.flag(Op::WorkshopFrameEmpty)) {
            r.action(Op::WorkshopReturnUnavailable);
            return;
        }
        if (!r.flag(Op::WorkshopFrameBgr) ||
            r.scalar(Op::WorkshopFrameBytes) > 64. * 1024. * 1024.) {
            failOp(r, Op::WorkshopRuntimeFailure, 1.);
        }
        if (!r.flag(Op::WorkshopFrameContinuous)) {
            r.action(Op::WorkshopCloneFrame);
        }
        r.action(Op::WorkshopReadObservationId);
        if (r.flag(Op::WorkshopObservationIdZero) ||
            !r.flag(Op::WorkshopFrameSequenceMatches) ||
            !r.flag(Op::WorkshopFrameSizeMatches)) {
            r.action(Op::WorkshopStartCopyTimer);
            r.action(Op::WorkshopCopyMappedFrame);
            r.action(Op::WorkshopMeasureCopyTime);
            r.action(Op::WorkshopCountFrameCopy);
            r.action(Op::WorkshopCacheFrameSequence);
            r.action(Op::WorkshopCacheFrameSize);
        }
        r.action(Op::WorkshopStampFrameTime);
        if (!r.flag(Op::WorkshopTelemetryTimerValid) ||
            r.scalar(Op::WorkshopTelemetryElapsed) >= 250.) {
            r.action(Op::WorkshopReportNested);
            r.action(Op::WorkshopRestartTelemetryTimer);
        }
        r.action(Op::WorkshopReturnFrame);
        return;
    }
    if (r.flag(Op::WorkshopHasLastFrameTime) && (kind == 1 || kind == 2) &&
        r.flag(Op::WorkshopRequestDown)) {
        r.action(Op::WorkshopAppendFrameInputSample);
        if (r.scalar(Op::WorkshopFrameInputSampleCount) > 128.) {
            r.action(Op::WorkshopRemoveFirstInputSample);
        }
    }
    r.action(Op::WorkshopForwardCommand);
}

void workshopReceive(const WorkflowRunner &r, double timeout) {
    r.action(Op::WorkshopStartReceiveTimer);
    while (r.scalar(Op::WorkshopReceiveElapsed) < timeout) {
        r.action(Op::WorkshopCheckpoint);
        r.action(Op::WorkshopReadStderr);
        if (r.scalar(Op::WorkshopStderrSize) > 65536.) {
            r.action(Op::WorkshopTrimStderr, {65536.});
        }
        r.action(Op::WorkshopReadStdout);
        if (r.scalar(Op::WorkshopBufferSize) > 16. * 1024. * 1024.) {
            failOp(r, Op::WorkshopRuntimeFailure, 2.);
        }
        while (r.flag(Op::WorkshopBufferHasLine)) {
            r.action(Op::WorkshopReadLine);
            r.action(Op::WorkshopConsumeLine);
            r.action(Op::WorkshopParseLine);
            if (r.flag(Op::WorkshopMessageRpc)) {
                if (r.flag(Op::WorkshopLoaded) &&
                    (!r.flag(Op::WorkshopMessageSessionMatches) ||
                     !r.flag(Op::WorkshopMessageRequestMatches))) {
                    failOp(r, Op::WorkshopRuntimeFailure, 3.);
                }
                if (!r.flag(Op::WorkshopLoaded) && !r.flag(Op::WorkshopPreHandshakeAllowed)) {
                    failOp(r, Op::WorkshopRuntimeFailure, 4.);
                }
                try {
                    r.action(Op::WorkshopRpcNested);
                    r.action(Op::WorkshopWriteRpcSuccess);
                } catch (const HostError &) {
                    const int kind = int(r.scalar(Op::ExceptionKind));
                    if (kind == 1 || kind == 4 || kind == 5 || kind == 7) {
                        throw;
                    }
                    r.action(Op::ClearException);
                    r.action(Op::WorkshopWriteRpcError);
                }
                continue;
            }
            if (r.flag(Op::WorkshopMessageFatal)) {
                failOp(r, Op::WorkshopRuntimeFailure, 5.);
            }
            if (!r.flag(Op::WorkshopMessageEmpty)) {
                r.action(Op::WorkshopReturnMessage);
                return;
            }
        }
        if (!r.flag(Op::WorkshopProcessRunning)) {
            failOp(r, Op::WorkshopRuntimeFailure, 6.);
        }
        r.action(Op::WorkshopWaitReadyRead, {15.});
    }
    failOp(r, Op::WorkshopRuntimeFailure, 7.);
}

void workshopStart(const WorkflowRunner &r) {
    if (r.flag(Op::WorkshopLoaded)) {
        return;
    }
    try {
        r.action(Op::WorkshopStartStartupTimer);
        r.action(Op::WorkshopResetFrameCounters);
        r.action(Op::WorkshopResetStartupMetrics);
        r.action(Op::WorkshopClearFrameInputSamples);
        r.action(Op::WorkshopInvalidateTelemetryTimer);
        r.action(Op::WorkshopNewSession);
        r.action(Op::WorkshopResolvePython);
        if (r.flag(Op::WorkshopPythonMissing)) {
            failOp(r, Op::WorkshopRuntimeFailure, 8.);
        }
        r.action(Op::WorkshopNewMappingName);
        r.action(Op::WorkshopCreateMapping);
        if (!r.flag(Op::WorkshopMappingPresent)) {
            failOp(r, Op::WorkshopRuntimeFailure, 9.);
        }
        r.action(Op::WorkshopMapImage);
        if (!r.flag(Op::WorkshopMappedPresent)) {
            failOp(r, Op::WorkshopRuntimeFailure, 10.);
        }
        r.action(Op::WorkshopSetEnvironment);
        r.action(Op::WorkshopSetWorkingDirectory);
        r.action(Op::WorkshopStartProcess);
        if (!r.flag(Op::WorkshopWaitStarted, {10000.})) {
            failOp(r, Op::WorkshopRuntimeFailure, 11.);
        }
        r.action(Op::WorkshopReceiveNested, {90000.});
        r.action(Op::WorkshopValidateHello);
        r.action(Op::WorkshopSetLoaded, {1.});
        r.action(Op::WorkshopLoadRuntimeParty);
        const int n = int(r.scalar(Op::WorkshopRuntimePartyCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::WorkshopSaveOriginalPolicy, {double(i)});
            r.action(Op::WorkshopAppendLoadCharacter, {double(i)});
        }
        r.action(Op::WorkshopCallLoad);
        r.action(Op::WorkshopSyncNested);
        r.action(Op::WorkshopMeasureStartup);
        r.action(Op::WorkshopClearPingSamples);
        for (int i = 0; i < 15; ++i) {
            r.action(Op::WorkshopStartPingTimer);
            r.action(Op::WorkshopCallPing);
            r.action(Op::WorkshopAppendPingSample);
        }
        r.action(Op::WorkshopSetMedianPing);
        r.action(Op::WorkshopReportNested);
    } catch (const HostError &) {
        r.action(Op::WorkshopStopNested);
        throw;
    }
}

void workshopCall(const WorkflowRunner &r) {
    const double busy = r.scalar(Op::WorkshopReadBusy);
    r.action(Op::WorkshopSetBusy, {1.});
    try {
        for (int i = 0; i < 7; ++i) {
            r.action(Op::WorkshopFillTaskContext, {double(i)});
        }
        r.action(Op::WorkshopAssignRequestId);
        r.action(Op::WorkshopFillRequestIdentity);
        r.action(Op::WorkshopFillTaskId);
        r.action(Op::WorkshopFillTaskConfig);
        r.action(Op::WorkshopFillHostState);
        r.action(Op::WorkshopWriteRequest);
        r.action(Op::WorkshopReceiveNested, {600000.});
        if (!r.flag(Op::WorkshopReplyEvent) || !r.flag(Op::WorkshopReplySessionMatches) ||
            !r.flag(Op::WorkshopReplyRequestMatches)) {
            failOp(r, Op::WorkshopRuntimeFailure, 12.);
        }
        if (!r.flag(Op::WorkshopReplyOk)) {
            failOp(r, Op::WorkshopRuntimeFailure, 13.);
        }
        r.action(Op::WorkshopSetBusy, {busy});
        r.action(Op::WorkshopReturnReplyData);
    } catch (const HostError &) {
        r.action(Op::WorkshopSetBusy, {busy});
        r.action(Op::WorkshopStopNested);
        try {
            r.action(Op::WorkshopReleaseCommand);
        } catch (const HostError &) {
        }
        throw;
    }
}

void workshopSync(const WorkflowRunner &r) {
    try {
        const int n = int(r.scalar(Op::WorkshopSyncCharacterCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::WorkshopSelectPolicyCharacter, {double(i)});
            if (!r.flag(Op::WorkshopPolicyHealerBool) ||
                !r.flag(Op::WorkshopPolicyShortTargetBool)) {
                failOp(r, Op::WorkshopRuntimeFailure, 14.);
            }
            r.action(Op::WorkshopCollectHealerPolicy);
            r.action(Op::WorkshopCollectShortPolicy);
        }
        r.action(Op::WorkshopApplyStateNested);
    } catch (const HostError &) {
        r.action(Op::WorkshopStopNested);
        try {
            r.action(Op::WorkshopReleaseCommand);
        } catch (const HostError &) {
        }
        throw;
    }
    r.action(Op::WorkshopCommitHealerPolicies);
    r.action(Op::WorkshopCommitShortPolicies);
    r.action(Op::WorkshopReportNested);
}

} // namespace

bool runApplication(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                    std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    // CommonConfig
    case WorkflowMethod::CommonReadJson:
        if (!r.flag(Op::CommonJsonOpenRead)) failOp(r, Op::CommonConfigFailure, 0.);
        r.action(Op::CommonJsonReadBytes);
        if (r.flag(Op::CommonJsonHasBom)) r.action(Op::CommonJsonRemoveBom);
        r.action(Op::CommonJsonParse);
        if (!r.flag(Op::CommonJsonParseOk) || !r.flag(Op::CommonJsonObject)) {
            failOp(r, Op::CommonConfigFailure, 1.);
        }
        r.action(Op::CommonJsonResult);
        return true;
    case WorkflowMethod::CommonWriteJson:
        r.action(Op::CommonJsonMakeDirectory);
        r.action(Op::CommonJsonSaveFile);
        r.action(Op::CommonJsonEncode);
        if (!r.flag(Op::CommonJsonOpenWrite) || !r.flag(Op::CommonJsonWrite) ||
            !r.flag(Op::CommonJsonCommit)) {
            failOp(r, Op::CommonConfigFailure, 2.);
        }
        return true;
    case WorkflowMethod::CommonConfigLoad:
        r.action(Op::CommonConfigReadIncoming);
        r.action(Op::CommonConfigIncomingBegin);
        while (r.flag(Op::CommonConfigIncomingMore)) {
            if (r.flag(Op::CommonConfigIncomingObject)) {
                r.action(Op::CommonConfigExistingSub);
                r.action(Op::CommonConfigIncomingSub);
                r.action(Op::CommonConfigSubBegin);
                while (r.flag(Op::CommonConfigSubMore)) {
                    r.action(Op::CommonConfigSubAssign);
                    r.action(Op::CommonConfigSubNext);
                }
                r.action(Op::CommonConfigAssignSub);
                r.action(Op::CommonConfigDropIncomingSub);
            } else {
                r.action(Op::CommonConfigAssignValue);
            }
            r.action(Op::CommonConfigIncomingNext);
        }
        r.action(Op::CommonConfigNormalize);
        return true;
    case WorkflowMethod::CommonConfigNormalize:
        r.action(Op::CommonConfigReadBox);
        if (r.flag(Op::CommonConfigRetiredProtocol)) r.action(Op::CommonConfigNetworkProtocol);
        for (int i = 0; i < 5; ++i) r.action(Op::CommonConfigRemoveRetiredKey, {double(i)});
        r.action(Op::CommonConfigStoreBox);
        r.action(Op::CommonConfigReadCapture);
        r.action(Op::CommonConfigRemoveAutoRegion);
        if (!r.flag(Op::CommonConfigCaptureIsDesktop)) r.action(Op::CommonConfigNormalizeCardFormat);
        r.action(Op::CommonConfigStoreCapture);
        return true;
    case WorkflowMethod::CommonConfigSave:
        r.action(Op::CommonConfigValidateCapture);
        r.action(Op::CommonConfigValidateBox);
        r.action(Op::CommonConfigWrite);
        return true;
    case WorkflowMethod::CommonConfigGet: {
        r.action(Op::CommonConfigSplitPath);
        const int n = int(r.scalar(Op::CommonConfigPartCount));
        for (int i = 0; i < n; ++i) r.action(Op::CommonConfigGetPart, {double(i)});
        return true;
    }
    case WorkflowMethod::CommonConfigSet:
        r.action(Op::CommonConfigSplitPath);
        if (r.scalar(Op::CommonConfigPartCount) == 1.) {
            r.action(Op::CommonConfigSetTop);
        } else {
            r.action(Op::CommonConfigReadSetSub);
            r.action(Op::CommonConfigSetSecond);
            r.action(Op::CommonConfigStoreSetSub);
        }
        return true;
    case WorkflowMethod::CommonConfigValidateCapture: {
        const bool local = r.flag(Op::CommonConfigSourceDesktop);
        const double source = r.scalar(Op::CommonConfigSourceCode);
        const bool card = source == 0.;
        if (source < 0.) failOp(r, Op::CommonConfigFailure, 3.);
        if (local && (r.scalar(Op::CommonConfigLocalBackendCode) < 0. ||
                      !std::isfinite(configNumber(r, 6)) ||
                      configNumber(r, 6) != configInteger(r, 6) ||
                      configInteger(r, 6) < 1. || configInteger(r, 6) > 1000.)) {
            failOp(r, Op::CommonConfigFailure, 4.);
        }
        r.action(Op::CommonConfigReadLocalTarget);
        if (local && r.scalar(Op::CommonConfigLocalBackendCode) == 1. &&
            !r.flag(Op::CommonConfigLocalTargetEmpty) &&
            r.scalar(Op::CommonConfigLocalTargetKind) < 0.) {
            failOp(r, Op::CommonConfigFailure, 5.);
        }
        if (card && r.scalar(Op::CommonConfigCardBackendCode) < 0.) {
            failOp(r, Op::CommonConfigFailure, 6.);
        }
        if (card && (configInteger(r, 0) < 2. || configInteger(r, 1) < 2. ||
                     configInteger(r, 0) > 8192. || configInteger(r, 1) > 8192. ||
                     !std::isfinite(configNumber(r, 2)) || configNumber(r, 2) <= 0. ||
                     configNumber(r, 2) > 1000.)) {
            failOp(r, Op::CommonConfigFailure, 7.);
        }
        if (card && !r.flag(Op::CommonConfigCardFormatSupported)) {
            failOp(r, Op::CommonConfigFailure, 8.);
        }
        if (configInteger(r, 3) < 1280. || configInteger(r, 4) < 720. ||
            configInteger(r, 3) > 8192. ||
            std::abs(configNumber(r, 3) / configNumber(r, 4) - 16. / 9.) > 0.01) {
            failOp(r, Op::CommonConfigFailure, 9.);
        }
        if (configNumber(r, 5) <= 0. || configNumber(r, 5) > 5.) {
            failOp(r, Op::CommonConfigFailure, 10.);
        }
        return true;
    }
    case WorkflowMethod::CommonConfigValidateBox:
        if (r.scalar(Op::CommonConfigProtocolCode) < 0.) failOp(r, Op::CommonConfigFailure, 11.);
        if (r.scalar(Op::CommonConfigProtocolCode) == 1. &&
            r.flag(Op::CommonConfigTargetEnabled) &&
            !r.flag(Op::CommonConfigInputTargetWindow)) {
            failOp(r, Op::CommonConfigFailure, 12.);
        }
        if (configInteger(r, 7) <= 0. || configInteger(r, 8) <= 0. ||
            (r.scalar(Op::CommonConfigProtocolCode) != 1. &&
             (!kmbox_timing::responseTimeout.contains(configNumber(r, 9)) ||
              configNumber(r, 10) <= 0. || configNumber(r, 11) <= 0.))) {
            failOp(r, Op::CommonConfigFailure, 13.);
        }
        if (!kmbox_timing::positionSettle.contains(configNumber(r, 12)) ||
            !kmbox_timing::uiClickHold.contains(configNumber(r, 13))) {
            failOp(r, Op::CommonConfigFailure, 14.);
        }
        if (r.flag(Op::CommonConfigDryRun)) return true;
        if (r.scalar(Op::CommonConfigProtocolCode) == 0. &&
            (!r.flag(Op::CommonConfigIpv4) || configInteger(r, 14) < 1. ||
             configInteger(r, 14) > 65535. || !r.flag(Op::CommonConfigUuidValid))) {
            failOp(r, Op::CommonConfigFailure, 15.);
        }
        return true;

    // Diagnostics
    case WorkflowMethod::SaveDiagnostic:
        r.action(Op::DiagnosticMetadata);
        if (r.flag(Op::DiagnosticMemoryStatus)) r.action(Op::DiagnosticMemoryFields);
        try {
            if (!r.flag(Op::DiagnosticMakeDirectory)) failOp(r, Op::DiagnosticFailure, 0.);
            for (int i = 0; i < 2; ++i) {
                r.action(Op::DiagnosticCreateInput, {double(i)});
                if (!r.flag(Op::DiagnosticOpenInput)) {
                    r.action(Op::DiagnosticDropInput);
                    continue;
                }
                r.action(Op::DiagnosticSeekTail);
                r.action(Op::DiagnosticCreateOutput, {double(i)});
                r.action(Op::DiagnosticReadTail, {65536.});
                if (!r.flag(Op::DiagnosticOpenOutput) || !r.flag(Op::DiagnosticWriteTail) ||
                    !r.flag(Op::DiagnosticCommitOutput)) {
                    failOp(r, Op::DiagnosticFailure, 1.);
                }
                r.action(Op::DiagnosticDropLog);
            }
            r.action(Op::DiagnosticWriteReport);
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 6.) throw;
            r.action(Op::ClearException);
            r.action(Op::DiagnosticDropLog);
            r.action(Op::DiagnosticWriteErrorField);
            r.action(Op::ClearException);
        }
        return true;

    // Dispatcher
    case WorkflowMethod::BusinessTasks: {
        const int n = int(r.scalar(Op::BuiltinTaskCount));
        for (int i = 0; i < n; ++i) {
            const int kind = int(r.scalar(Op::LoadBuiltinTask, {double(i)}));
            r.action(Op::AppendBuiltinTask, {(kind == 0 || kind == 1) ? 1. : 0., 0.1});
        }
        return true;
    }
    case WorkflowMethod::DispatchBusinessTask: {
        if (a[0] == 1. && r.flag(Op::TaskAutoCloseIntro) && !r.flag(Op::TaskPartyVisible)) {
            const double now = r.now();
            if (now - r.scalar(Op::TaskIntroScanAt) >= 2.) {
                r.action(Op::TaskSetIntroScanAt, {now});
                if (r.flag(Op::TaskCombatIntroVisible)) {
                    r.action(Op::TaskCloseCombatIntro);
                    out[0] = 1.;
                    return true;
                }
            }
        }
        const int task = int(a[0]);
        switch (task) {
        case 0:
            return true;
        case 1:
            try {
                out[0] = r.scalar(Op::RunAutomaticCombat);
                return true;
            } catch (const HostError &) {
                if (!r.flag(Op::TaskErrorCharacterDead)) throw;
                r.action(Op::ClearException);
                const bool enabled = r.flag(Op::TaskDeathRecoveryEnabled);
                const int limit = std::clamp(int(r.scalar(Op::TaskDeathRecoveryLimit)), 1, 10);
                const double now = r.now();
                if (now - r.scalar(Op::TaskLastDeathRecovery) > 300.) {
                    r.action(Op::TaskSetDeathRecoveries, {0.});
                }
                if (!enabled) {
                    r.action(Op::RethrowHandled);
                    throw HostError{kHostError};
                }
                const double cnt = r.scalar(Op::TaskDeathRecoveryCount) + 1.;
                r.action(Op::TaskSetDeathRecoveries, {cnt});
                if (cnt > double(limit)) {
                    r.action(Op::RethrowHandled);
                    throw HostError{kHostError};
                }
                r.action(Op::TaskRecoverStartingPopup);
                r.action(Op::TaskStoreRecoveryTime, {r.now()});
                if (r.flag(Op::TaskHasInfo)) r.action(Op::TaskReportCombatRecovery);
                out[0] = 1.;
                return true;
            }
        case 2:
            r.action(Op::DispatchMultiAccountDaily);
            break;
        case 3:
            r.action(Op::DispatchDaily, {r.scalar(Op::TaskEnhancedSuffix)});
            break;
        case 4:
            r.action(Op::DispatchEchoFarm, {r.scalar(Op::TaskEnhancedSuffix)});
            break;
        case 5:
            r.action(Op::DispatchNightmare);
            break;
        case 6:
        case 7:
        case 8:
            r.action(Op::DispatchDomain, {a[0] - 6., r.scalar(Op::TaskEnhancedSuffix)});
            break;
        case 9:
            r.action(Op::DispatchGarden);
            break;
        case 10:
            r.action(Op::DispatchMergeEcho);
            break;
        case 11:
            r.action(Op::DispatchEnhanceEcho);
            break;
        case 12:
            r.action(Op::DispatchChangeEcho);
            break;
        case 13:
        case 14:
        case 15:
        case 16:
        case 17:
        case 18:
            r.action(Op::DispatchPythonActivity);
            break;
        default:
            r.action(Op::UnknownBusinessTask);
            throw HostError{kHostError};
        }
        out[0] = 1.;
        return true;
    }

    // Profile
    case WorkflowMethod::ProfileInitialize:
        if (r.flag(Op::ProfileOverridesExist)) {
            r.action(Op::ProfileReadOverrides);
            for (int section = 0; section < 2; ++section) {
                r.action(Op::ProfileSelectSection, {double(section)});
                r.action(Op::ProfileClearGroups);
                const int n = int(r.scalar(Op::ProfileGroupCount));
                for (int i = 0; i < n; ++i) {
                    r.action(Op::ProfileLoadGroup, {double(i)});
                    r.action(Op::ProfileLoadPatch);
                    if (r.flag(Op::ProfilePatchNameString) && section != 0) {
                        r.action(Op::ProfilePatchName);
                    }
                    if (r.flag(Op::ProfilePatchDescriptionString)) {
                        r.action(Op::ProfilePatchDescription);
                    }
                    r.action(Op::ProfileReadPatchFields);
                    r.action(Op::ProfileClearFields);
                    const int fields = int(r.scalar(Op::ProfileFieldCount));
                    for (int j = 0; j < fields; ++j) {
                        r.action(Op::ProfileLoadField, {double(j)});
                        if (r.flag(Op::ProfileFieldRemoved)) continue;
                        const double kind = r.scalar(Op::ProfileExitKeyKind);
                        if (kind == 1.) r.action(Op::ProfileExitTaskLabels);
                        if (kind == 2.) r.action(Op::ProfileExitErrorLabel);
                        r.action(Op::ProfileTakeFieldChange);
                        const int changes = int(r.scalar(Op::ProfileChangeCount));
                        for (int k = 0; k < changes; ++k) {
                            r.action(Op::ProfileApplyFieldChange, {double(k)});
                        }
                        r.action(Op::ProfileAppendField);
                    }
                    r.action(Op::ProfileReadExtraKeys);
                    const int extras = int(r.scalar(Op::ProfileExtraCount));
                    for (int j = 0; j < extras; ++j) {
                        r.action(Op::ProfileLoadExtraField, {double(j)});
                        r.action(Op::ProfileAppendField);
                    }
                    r.action(Op::ProfileStoreFields);
                    r.action(Op::ProfileAppendGroup);
                }
                r.action(Op::ProfileStoreSection);
            }
        }
        r.action(Op::ProfileMakeDirectory);
        profileSections(r, [&] {
            r.action(Op::ProfileLoadDefaultConfig);
            if (r.flag(Op::ProfileSavedConfigExists)) {
                r.action(Op::ProfileReadSavedConfig);
                const int n = int(r.scalar(Op::ProfileSavedKeyCount));
                for (int i = 0; i < n; ++i) r.action(Op::ProfileOverlaySavedKey, {double(i)});
            }
            r.action(Op::ProfileStoreInitialConfig);
        });
        return true;
    case WorkflowMethod::ProfileFilename:
        if (r.flag(Op::ProfileIdEmpty) || r.flag(Op::ProfileIdForwardSlash) ||
            r.flag(Op::ProfileIdBackwardSlash) || r.flag(Op::ProfileIdParent)) {
            failOp(r, Op::ProfileFailure, 0.);
        }
        r.action(Op::ProfileBuildFilename);
        return true;
    case WorkflowMethod::ProfileDefaults:
        for (int section = 0; section < 2; ++section) {
            r.action(Op::ProfileSelectSection, {double(section)});
            const int n = int(r.scalar(Op::ProfileGroupCount));
            for (int i = 0; i < n; ++i) {
                r.action(Op::ProfileLoadGroup, {double(i)});
                if (!r.flag(Op::ProfileGroupMatchesRequest)) continue;
                const int fields = int(r.scalar(Op::ProfileFieldCount));
                for (int j = 0; j < fields; ++j) {
                    r.action(Op::ProfileLoadField, {double(j)});
                    r.action(Op::ProfileCopyDefaultField);
                }
                if (r.flag(Op::ProfileGroupHasTrigger)) r.action(Op::ProfileCopyDefaultEnabled);
                return true;
            }
        }
        failOp(r, Op::ProfileFailure, 1.);
    case WorkflowMethod::ProfileGroup:
        r.action(Op::LockProfile);
        if (!r.flag(Op::ProfileValueGroupExists)) failOp(r, Op::ProfileFailure, 1.);
        r.action(Op::ProfileReturnGroup);
        return true;
    case WorkflowMethod::ProfileValue:
        r.action(Op::ProfileReadRequestedGroup);
        if (r.flag(Op::ProfileValueExists)) r.action(Op::ProfileReturnValue);
        else r.action(Op::ProfileReturnFallback);
        return true;
    case WorkflowMethod::ProfileSet:
        r.action(Op::LockProfile);
        r.action(Op::ProfileReadRequestedGroup);
        profileSections(r, [&] {
            if (!r.flag(Op::ProfileGroupMatchesRequest)) return;
            const int fields = int(r.scalar(Op::ProfileFieldCount));
            for (int i = 0; i < fields; ++i) {
                r.action(Op::ProfileLoadField, {double(i)});
                if (r.flag(Op::ProfileFieldMatchesRequest)) r.action(Op::ProfileStoreSpec);
            }
        });
        if (r.flag(Op::ProfileIsEnabledKey)) {
            if (!r.flag(Op::ProfileInputBool)) failOp(r, Op::ProfileFailure, 2.);
        } else {
            if (r.flag(Op::ProfileSpecEmpty)) failOp(r, Op::ProfileFailure, 3.);
            const int kind = int(r.scalar(Op::ProfileSpecKind));
            if (kind == 1 && !r.flag(Op::ProfileInputBool)) failOp(r, Op::ProfileFailure, 4.);
            if (kind == 2 || kind == 3) {
                if (!r.flag(Op::ProfileInputNumber)) failOp(r, Op::ProfileFailure, 5.);
                const double n = r.scalar(Op::ProfileInputDouble);
                if (!std::isfinite(n)) failOp(r, Op::ProfileFailure, 5.);
                if (kind == 2 && std::floor(n) != n) failOp(r, Op::ProfileFailure, 6.);
                if (r.flag(Op::ProfileMinimumNumber) && n < r.scalar(Op::ProfileMinimum)) {
                    failOp(r, Op::ProfileFailure, 7.);
                }
                if (r.flag(Op::ProfileMaximumNumber) && n > r.scalar(Op::ProfileMaximum)) {
                    failOp(r, Op::ProfileFailure, 8.);
                }
            }
            if (kind == 4 && !r.flag(Op::ProfileOptionContains)) failOp(r, Op::ProfileFailure, 9.);
            if (kind == 5 && !r.flag(Op::ProfileInputString)) failOp(r, Op::ProfileFailure, 10.);
            if (kind == 6 && !r.flag(Op::ProfileInputArray)) failOp(r, Op::ProfileFailure, 11.);
        }
        r.action(Op::ProfileSetConfigValue);
        r.action(Op::ProfileWriteConfig);
        r.action(Op::ProfileStoreConfig);
        return true;
    case WorkflowMethod::ProfileReset: {
        r.action(Op::LockProfile);
        r.action(Op::ProfileReadRequestedGroup);
        r.action(Op::ProfileReadInitialDefaults);
        const int n = int(r.scalar(Op::ProfileInitialKeyCount));
        for (int i = 0; i < n; ++i) {
            if (!r.flag(Op::ProfileInitialKeyEnabled, {double(i)})) {
                r.action(Op::ProfileResetKey, {double(i)});
            }
        }
        r.action(Op::ProfileWriteConfig);
        r.action(Op::ProfileStoreConfig);
        return true;
    }
    case WorkflowMethod::ProfileCatalog:
        r.action(Op::LockProfile);
        r.action(Op::ProfileCopySchema);
        for (int section = 0; section < 2; ++section) {
            r.action(Op::ProfileSelectSection, {double(section)});
            r.action(Op::ProfileClearGroups);
            const int n = int(r.scalar(Op::ProfileGroupCount));
            for (int i = 0; i < n; ++i) {
                r.action(Op::ProfileLoadGroup, {double(i)});
                r.action(Op::ProfileReadCatalogConfig);
                r.action(Op::ProfileClearFields);
                const int fields = int(r.scalar(Op::ProfileFieldCount));
                for (int j = 0; j < fields; ++j) {
                    r.action(Op::ProfileLoadField, {double(j)});
                    r.action(Op::ProfileReadVisibility);
                    const int vc = int(r.scalar(Op::ProfileVisibilityCount));
                    bool visible = true;
                    for (int k = 0; k < vc; ++k) {
                        if (!r.flag(Op::ProfileVisibilityMatches, {double(k)})) visible = false;
                    }
                    if (!visible) continue;
                    r.action(Op::ProfileFillCurrentValue);
                    r.action(Op::ProfileAppendField);
                }
                r.action(Op::ProfileStoreFields);
                if (r.flag(Op::ProfileGroupHasTrigger)) r.action(Op::ProfileFillCurrentEnabled);
                r.action(Op::ProfileAppendGroup);
            }
            r.action(Op::ProfileStoreCatalogSection);
        }
        r.action(Op::ProfileFillPreferences);
        return true;

    // ResourceFailure
    case WorkflowMethod::ResourceMemoryFailure:
        if (r.flag(Op::ResourceIsBadAlloc)) {
            out[0] = 1.;
            return true;
        }
        if (r.flag(Op::ResourceIsCvException)) {
            out = r.call(Op::ResourceCvNoMemory);
            return true;
        }
        r.action(Op::ResourceReadErrorText);
        out[0] = (r.flag(Op::ResourceTextContains, {0.}) || r.flag(Op::ResourceTextContains, {1.}))
                     ? 1.
                     : 0.;
        return true;
    case WorkflowMethod::ResourceReserveCreate:
        if (r.flag(Op::ResourceMemoryStatus) && r.flag(Op::ResourceCapacityAvailable)) {
            r.action(Op::ResourceAllocate);
        }
        return true;
    case WorkflowMethod::ResourceReserveRelease:
        if (!r.flag(Op::ResourceHasBuffer) || !r.flag(Op::ResourceFree)) return true;
        r.action(Op::ResourceClearBuffer);
        out[0] = 1.;
        return true;
    case WorkflowMethod::ResourceReserveRead:
        try {
            r.action(Op::ResourceReadAction);
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 6. || !r.flag(Op::ResourceCaughtMemoryFailure) ||
                !r.flag(Op::ResourceRelease)) {
                throw;
            }
            r.action(Op::ClearException);
            r.action(Op::ResourceReport);
            r.action(Op::ResourceReadAction);
        }
        return true;
    case WorkflowMethod::ResourceFailureText:
        if (r.flag(Op::ResourceGivenMemoryFailure)) r.action(Op::ResourceLowMemoryText);
        else r.action(Op::ResourceOriginalText);
        return true;
    case WorkflowMethod::ResourceRetryNonmovable:
        if (!r.flag(Op::ResourceCaughtMemoryFailure) || !r.flag(Op::ResourceRelease)) return true;
        r.action(Op::ResourceReport);
        out[0] = 1.;
        return true;

    // Scheduler
    case WorkflowMethod::ScheduleInitialize:
        if (r.flag(Op::ScheduleUserEmpty)) r.action(Op::ScheduleFillCurrentUser);
        if (!r.flag(Op::ScheduleHasCommand)) r.action(Op::ScheduleFillDefaultCommand);
        r.action(Op::ScheduleBuildPrefix);
        return true;
    case WorkflowMethod::ScheduleCurrentUser: {
        if (!r.flag(Op::ScheduleOpenToken)) failOp(r, Op::ScheduleFailure, 0.);
        r.action(Op::ScheduleQueryTokenSize);
        r.action(Op::ScheduleAllocateToken);
        const bool read = r.flag(Op::ScheduleReadToken);
        r.action(Op::ScheduleCloseToken);
        if (!read) failOp(r, Op::ScheduleFailure, 1.);
        if (!r.flag(Op::ScheduleConvertSid)) failOp(r, Op::ScheduleFailure, 2.);
        r.action(Op::ScheduleReadSidString);
        r.action(Op::ScheduleFreeSid);
        return true;
    }
    case WorkflowMethod::ScheduleRunCommand:
        r.action(Op::ScheduleHideCommandWindow);
        r.action(Op::ScheduleStartCommand);
        if (!r.flag(Op::ScheduleCommandStarted, {5000.})) failOp(r, Op::ScheduleFailure, 3.);
        if (!r.flag(Op::ScheduleCommandFinished, {10000.})) {
            r.action(Op::ScheduleKillCommand);
            r.action(Op::ScheduleWaitCommand, {1000.});
            failOp(r, Op::ScheduleFailure, 4.);
        }
        if (!r.flag(Op::ScheduleCommandNormal) || r.scalar(Op::ScheduleCommandExitCode) != 0.) {
            failOp(r, Op::ScheduleFailure, 5.);
        }
        r.action(Op::ScheduleReadCommandOutput);
        return true;
    case WorkflowMethod::ScheduleQuoteArgument: {
        r.action(Op::ScheduleQuoteStart);
        const int length = int(r.scalar(Op::ScheduleQuoteLength));
        int slashes = 0;
        for (int i = 0; i < length; ++i) {
            const uint16_t c = uint16_t(r.scalar(Op::ScheduleQuoteUnit, {double(i)}));
            if (c == 92) {
                slashes += 1;
                continue;
            }
            r.action(Op::ScheduleQuoteAppendUnit,
                     {double(i), double(c == 34 ? slashes * 2 + 1 : slashes)});
            slashes = 0;
        }
        r.action(Op::ScheduleQuoteFinish, {double(slashes * 2)});
        return true;
    }
    case WorkflowMethod::ScheduleNumber: {
        const double n =
            r.flag(Op::ScheduleNumberUndefined) ? a[0] : r.scalar(Op::ScheduleNumberValue);
        if (!std::isfinite(n) || n != std::floor(n) || n < a[1] || n > a[2]) {
            failOp(r, Op::ScheduleFailure, 6.);
        }
        out[0] = n;
        return true;
    }
    case WorkflowMethod::ScheduleXml:
        scheduleXml(r);
        return true;
    case WorkflowMethod::ScheduleRegistry:
        if (r.flag(Op::ScheduleRegistryExists)) r.action(Op::ScheduleReadRegistry);
        return true;
    case WorkflowMethod::ScheduleSave:
        r.action(Op::ScheduleMakeDirectory);
        r.action(Op::ScheduleWriteRegistry);
        return true;
    case WorkflowMethod::ScheduleValidateName:
        if (!r.flag(Op::ScheduleNamePrefix) || !r.flag(Op::ScheduleNameId)) {
            failOp(r, Op::ScheduleFailure, 10.);
        }
        return true;
    case WorkflowMethod::ScheduleList: {
        r.action(Op::ScheduleLoadRegistry);
        const int n = int(r.scalar(Op::ScheduleRegistryCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::ScheduleSelectEntry, {double(i)});
            r.action(Op::ScheduleValidateSelectedName);
            r.action(Op::ScheduleAppendEntry);
        }
        return true;
    }
    case WorkflowMethod::ScheduleRegister:
        r.action(Op::ScheduleCreateTemporaryDirectory);
        if (!r.flag(Op::ScheduleTemporaryDirectoryValid)) failOp(r, Op::ScheduleFailure, 11.);
        r.action(Op::ScheduleTemporaryPath);
        r.action(Op::ScheduleCreateFile);
        r.action(Op::ScheduleEncodeXml);
        if (!r.flag(Op::ScheduleOpenFile) || !r.flag(Op::ScheduleWriteFile) ||
            !r.flag(Op::ScheduleFlushFile)) {
            failOp(r, Op::ScheduleFailure, 12.);
        }
        r.action(Op::ScheduleDestroyFile);
        r.action(Op::ScheduleInvokeCreate);
        return true;
    case WorkflowMethod::ScheduleAdd:
        r.action(Op::ScheduleSetNewEnabled);
        r.action(Op::ScheduleBuildDefinition);
        r.action(Op::ScheduleGenerateName);
        r.action(Op::ScheduleRegisterDefinition);
        r.action(Op::ScheduleLoadRegistry);
        r.action(Op::ScheduleStoreSettings);
        try {
            r.action(Op::ScheduleSaveRegistry);
        } catch (const HostError &) {
            try {
                r.action(Op::ScheduleInvokeDelete);
            } catch (const HostError &) {
            }
            throw;
        }
        r.action(Op::ScheduleReturnName);
        return true;
    case WorkflowMethod::ScheduleUpdate:
        r.action(Op::ScheduleValidateRequestedName);
        r.action(Op::ScheduleLoadRegistry);
        if (!r.flag(Op::ScheduleRequestedExists)) failOp(r, Op::ScheduleFailure, 13.);
        r.action(Op::ScheduleReadPrevious);
        r.action(Op::ScheduleRemoveSettingsName);
        r.action(Op::ScheduleRestoreEnabled);
        r.action(Op::ScheduleBuildDefinition);
        r.action(Op::ScheduleRegisterDefinition);
        r.action(Op::ScheduleStoreSettings);
        try {
            r.action(Op::ScheduleSaveRegistry);
        } catch (const HostError &) {
            try {
                r.action(Op::ScheduleRollbackDefinition);
            } catch (const HostError &) {
            }
            throw;
        }
        return true;
    case WorkflowMethod::ScheduleRemove:
        r.action(Op::ScheduleValidateRequestedName);
        r.action(Op::ScheduleLoadRegistry);
        if (!r.flag(Op::ScheduleRequestedExists)) failOp(r, Op::ScheduleFailure, 13.);
        r.action(Op::ScheduleInvokeDelete);
        r.action(Op::ScheduleRemoveEntry);
        r.action(Op::ScheduleSaveRegistry);
        return true;
    case WorkflowMethod::ScheduleSetEnabled:
        r.action(Op::ScheduleValidateRequestedName);
        r.action(Op::ScheduleLoadRegistry);
        if (!r.flag(Op::ScheduleRequestedExists)) failOp(r, Op::ScheduleFailure, 13.);
        r.action(Op::ScheduleInvokeEnabled, {a[0]});
        r.action(Op::ScheduleReadPrevious);
        r.action(Op::ScheduleUpdateEnabled, {a[0]});
        r.action(Op::ScheduleStorePrevious);
        r.action(Op::ScheduleSaveRegistry);
        return true;

    // Scripts
    case WorkflowMethod::ScriptEnvironment:
        for (int i = 0; i < 4; ++i) r.action(Op::ScriptRemoveEnvironment, {double(i)});
        for (int i = 0; i < 3; ++i) r.action(Op::ScriptInsertEnvironment, {double(i)});
        return true;
    case WorkflowMethod::ScriptManage:
        r.action(Op::ScriptResolveRuntime);
        if (r.flag(Op::ScriptPythonEmpty)) failOp(r, Op::ScriptFailure, 0.);
        r.action(Op::ScriptSetEnvironment);
        r.action(Op::ScriptSetWorkingDirectory);
        r.action(Op::ScriptStartManager);
        if (!r.flag(Op::ScriptWaitStarted, {10000.})) failOp(r, Op::ScriptFailure, 1.);
        r.action(Op::ScriptWriteManagerRequest);
        r.action(Op::ScriptCloseWriteChannel);
        if (!r.flag(Op::ScriptWaitFinished, {60000.})) {
            r.action(Op::ScriptKillProcess);
            r.action(Op::ScriptWaitFinishedIgnored, {2000.});
            failOp(r, Op::ScriptFailure, 2.);
        }
        r.action(Op::ScriptReadManagerReply);
        if (r.scalar(Op::ScriptExitCode) != 0. || !r.flag(Op::ScriptManagerReplyOk)) {
            failOp(r, Op::ScriptFailure, 3.);
        }
        r.action(Op::ScriptReturnManagerData);
        return true;
    case WorkflowMethod::ScriptCatalogue:
        if (r.flag(Op::ScriptCatalogueExists)) r.action(Op::ScriptReadCatalogue);
        return true;
    case WorkflowMethod::RecordedScript: {
        if (!r.flag(Op::RecordedClassNameValid)) failOp(r, Op::ScriptFailure, 4.);
        r.action(Op::RecordedScriptHeader);
        const int n = int(r.scalar(Op::RecordedEventCount));
        double previous = 0.;
        for (int i = 0; i < n; ++i) {
            r.action(Op::LoadRecordedEvent, {double(i)});
            const double time = r.scalar(Op::RecordedEventTime);
            if (!std::isfinite(time) || time < previous) failOp(r, Op::ScriptFailure, 5.);
            if (time > previous + 0.001) r.action(Op::RecordedAppendWait, {time - previous});
            previous = time;
            r.action(Op::RecordedPrepareFields);
            switch (int(r.scalar(Op::RecordedEventKind))) {
            case 0: r.action(Op::RecordedAppendKey); break;
            case 1: r.action(Op::RecordedAppendMouseDown); break;
            case 2: r.action(Op::RecordedAppendMouseUp); break;
            case 3: r.action(Op::RecordedAppendMove); break;
            case 4: r.action(Op::RecordedAppendWheel); break;
            default: failOp(r, Op::ScriptFailure, 17.);
            }
        }
        if (n == 0) r.action(Op::RecordedAppendPass);
        return true;
    }
    case WorkflowMethod::ScriptStop:
        if (r.flag(Op::ScriptProcessRunning)) {
            r.action(Op::ScriptKillProcess);
            r.action(Op::ScriptWaitFinishedIgnored, {2000.});
        }
        r.action(Op::ScriptReleaseInput);
        if (r.flag(Op::ScriptMappedPresent)) r.action(Op::ScriptUnmapImage);
        if (r.flag(Op::ScriptMappingPresent)) r.action(Op::ScriptCloseMapping);
        r.action(Op::ScriptResetMappedPointer);
        r.action(Op::ScriptResetMappingHandle);
        r.action(Op::ScriptClearBuffer);
        r.action(Op::ScriptClearErrors);
        return true;
    case WorkflowMethod::ScriptWrite:
        r.action(Op::ScriptEncodeMessage);
        if (!r.flag(Op::ScriptWriteMessage)) failOp(r, Op::ScriptFailure, 18.);
        r.action(Op::ScriptWaitWritten, {1000.});
        return true;
    case WorkflowMethod::ScriptRpc:
        scriptRpc(r);
        return true;
    case WorkflowMethod::ScriptReceive:
        scriptReceive(r);
        return true;
    case WorkflowMethod::ScriptStart:
        scriptStart(r);
        return true;
    case WorkflowMethod::ScriptRun:
        try {
            r.action(Op::ScriptStartNested);
            const int fields = int(r.scalar(Op::ScriptFieldCount));
            for (int i = 0; i < fields; ++i) r.action(Op::ScriptCopyFieldDefault, {double(i)});
            if (r.flag(Op::ScriptDefinitionTrigger) && r.flag(Op::ScriptSavedValuesExist)) {
                r.action(Op::ScriptReadSavedValues);
                const int sc = int(r.scalar(Op::ScriptSavedValueCount));
                for (int i = 0; i < sc; ++i) {
                    r.action(Op::ScriptSelectSavedValue, {double(i)});
                    if (r.flag(Op::ScriptDefaultContainsSavedKey)) {
                        r.action(Op::ScriptOverlaySavedValue);
                    }
                }
            }
            r.action(Op::ScriptWriteRunRequest);
            r.action(Op::ScriptReceiveNested);
            if (!r.flag(Op::ScriptReplyOk)) failOp(r, Op::ScriptFailure, 19.);
            r.action(Op::ScriptReturnReplyData);
        } catch (const HostError &) {
            r.action(Op::ScriptStopNested);
            throw;
        }
        return true;

    // Updates
    case WorkflowMethod::UpdateTrustedDownload: {
        if (!r.flag(Op::UpdateUrlHttps) || !r.flag(Op::UpdateUrlUserInfoEmpty)) return true;
        const double port = r.scalar(Op::UpdateUrlPort);
        if (port != -1. && r.scalar(Op::UpdateUrlPort) != 443.) return true;
        out = r.call(Op::UpdateUrlTrustedHost);
        return true;
    }
    case WorkflowMethod::UpdateNewerReleases: {
        r.action(Op::UpdateParseInstalledVersion);
        if (!r.flag(Op::UpdateInstalledValid)) failOp(r, Op::UpdatePolicyFailure, 0.);
        const int n = int(r.scalar(Op::UpdateReleaseCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::UpdateSelectRelease, {double(i)});
            r.action(Op::UpdateReadTag);
            r.action(Op::UpdateParseTagVersion);
            if (!r.flag(Op::UpdateTagValid) || r.flag(Op::UpdateReleaseDraft) ||
                r.flag(Op::UpdatePublicationEmpty) ||
                (a[0] == 0. &&
                 (r.flag(Op::UpdateReleasePreview) || r.flag(Op::UpdateVersionHasPreview))) ||
                r.scalar(Op::UpdateCompareInstalled) <= 0. || r.flag(Op::UpdateTagSeen)) {
                continue;
            }
            r.action(Op::UpdateCreateRelease);
            const bool preview =
                r.flag(Op::UpdateReleasePreview) || r.flag(Op::UpdateVersionHasPreview);
            r.action(Op::UpdateAssignPreview, {preview ? 1. : 0.});
            r.action(Op::UpdateAssetBaseUrl);
            const int ac = int(r.scalar(Op::UpdateAssetCount));
            for (int j = 0; j < ac; ++j) {
                r.action(Op::UpdateSelectAsset, {double(j)});
                if (!r.flag(Op::UpdateAssetUploaded)) continue;
                r.action(Op::UpdateReadAssetName);
                r.action(Op::UpdateReadAssetUrl);
                if (!r.flag(Op::UpdateAssetUrlMatches)) continue;
                if (r.flag(Op::UpdateAssetPackageName)) {
                    r.action(Op::UpdateAssignPackageUrl);
                    r.action(Op::UpdateAssignPackageSize);
                    r.action(Op::UpdateReadAssetDigest);
                    if (r.flag(Op::UpdateDigestSha256Prefix)) r.action(Op::UpdateAssignPackageDigest);
                } else if (r.flag(Op::UpdateAssetChecksumsName)) {
                    r.action(Op::UpdateAssignChecksumsUrl);
                }
            }
            r.action(Op::UpdateRememberTag);
            r.action(Op::UpdateAppendRelease);
        }
        r.action(Op::UpdateSortReleases);
        return true;
    }
    case WorkflowMethod::UpdateSummary: {
        r.action(Op::UpdateSplitSummary);
        const int n = int(r.scalar(Op::UpdateSummaryLineCount));
        int selected = 0;
        for (int i = 0; i < n; ++i) {
            r.action(Op::UpdateSelectSummaryLine, {double(i)});
            r.action(Op::UpdateTrimSummaryLine);
            if (r.flag(Op::UpdateSummaryLineEmpty)) continue;
            bool skip = false;
            for (int j = 0; j < 6; ++j) {
                if (r.flag(Op::UpdateSummaryIgnoredPrefix, {double(j)})) {
                    skip = true;
                    break;
                }
            }
            if (skip) continue;
            r.action(Op::UpdateAppendSummaryLine, {240.});
            selected += 1;
            if (selected == 6) break;
        }
        if (selected == 0) r.action(Op::UpdateReturnEmptySummary);
        else r.action(Op::UpdateJoinSummary);
        return true;
    }
    case WorkflowMethod::UpdatePackageChecksum: {
        r.action(Op::UpdateCreateChecksumPattern);
        r.action(Op::UpdateSplitChecksumText);
        const int n = int(r.scalar(Op::UpdateChecksumLineCount));
        bool found = false;
        for (int i = 0; i < n; ++i) {
            r.action(Op::UpdateMatchChecksumLine, {double(i)});
            if (!r.flag(Op::UpdateChecksumLineMatches)) continue;
            if (found) failOp(r, Op::UpdatePolicyFailure, 1.);
            r.action(Op::UpdateAssignChecksum);
            found = true;
        }
        if (!found) failOp(r, Op::UpdatePolicyFailure, 2.);
        return true;
    }
    case WorkflowMethod::UpdateInstallationBusy: {
        r.action(Op::UpdateOpenInstallLock);
        if (r.flag(Op::UpdateInstallLockOpened)) {
            r.action(Op::UpdateCloseInstallLock);
            return true;
        }
        const uint32_t err = uint32_t(r.scalar(Op::UpdateInstallLockError));
        out[0] = (err == 5 || err == 32 || err == 33) ? 1. : 0.;
        return true;
    }
    case WorkflowMethod::UpdateReleaseInstallable:
        out[0] = (!r.flag(Op::UpdatePackageUrlEmpty) && !r.flag(Op::UpdateChecksumsUrlEmpty) &&
                  a[0] > 0.)
                     ? 1.
                     : 0.;
        return true;
    case WorkflowMethod::UpdateClientInitialize:
        r.action(Op::UpdateClientSingleShot);
        r.action(Op::UpdateClientBindTimeout);
        return true;
    case WorkflowMethod::UpdateClientFail:
        r.action(Op::UpdateClientCancelNested);
        r.action(Op::UpdateClientEmitFailure);
        return true;
    case WorkflowMethod::UpdateClientCancel:
        r.action(Op::UpdateClientSetBusy, {0.});
        r.action(Op::UpdateClientStopDeadline);
        if (r.flag(Op::UpdateClientReplyPresent)) {
            r.action(Op::UpdateClientSaveReply);
            r.action(Op::UpdateClientClearReply);
            r.action(Op::UpdateClientDisconnectReply);
            r.action(Op::UpdateClientAbortReply);
            r.action(Op::UpdateClientDeleteReplyLater);
        }
        if (r.flag(Op::UpdateClientOutputPresent)) {
            r.action(Op::UpdateClientCancelOutput);
            r.action(Op::UpdateClientDeleteOutput);
            r.action(Op::UpdateClientResetOutput);
        }
        return true;
    case WorkflowMethod::UpdateClientGet:
        r.action(Op::UpdateClientClearBuffer);
        r.action(Op::UpdateClientResetReceived);
        r.action(Op::UpdateClientCreateRequest);
        r.action(Op::UpdateClientUserAgent);
        r.action(Op::UpdateClientAcceptHeader);
        r.action(Op::UpdateClientRedirectPolicy);
        r.action(Op::UpdateClientTransferTimeout, {30000.});
        if (r.flag(Op::UpdateClientHasTransport)) r.action(Op::UpdateClientStartTransport);
        else r.action(Op::UpdateClientStartNetwork);
        r.action(Op::UpdateClientReadBufferLimit, {1024. * 1024.});
        r.action(Op::UpdateClientStartDeadline, {a[1] != 0. ? 30. * 60. * 1000. : 30000.});
        r.action(Op::UpdateClientBindReadyRead, {a[0], a[1]});
        r.action(Op::UpdateClientBindFinished);
        return true;
    case WorkflowMethod::UpdateClientReadyRead:
        r.action(Op::UpdateClientReadChunk);
        r.action(Op::UpdateClientAccumulateReceived);
        if (r.scalar(Op::UpdateClientReceived) > a[0]) {
            r.action(Op::UpdateClientFailLargeFile);
            return true;
        }
        if (a[1] != 0.) {
            if (!r.flag(Op::UpdateClientOutputPresent) || !r.flag(Op::UpdateClientWriteChunk)) {
                r.action(Op::UpdateClientFailWrite);
                return true;
            }
            r.action(Op::UpdateClientHashChunk);
            r.action(Op::UpdateClientEmitProgress);
        } else {
            r.action(Op::UpdateClientAppendChunk);
        }
        return true;
    case WorkflowMethod::UpdateClientFinished: {
        r.action(Op::UpdateClientSaveReply);
        if (!r.flag(Op::UpdateClientSavedReplyPresent)) return true;
        r.action(Op::UpdateClientReadHttpStatus);
        r.action(Op::UpdateClientReadNetworkError);
        r.action(Op::UpdateClientReadNetworkMessage);
        r.action(Op::UpdateClientReadFinalUrl);
        r.action(Op::UpdateClientClearReply);
        r.action(Op::UpdateClientDeleteReplyLater);
        r.action(Op::UpdateClientStopDeadline);
        const double status = r.scalar(Op::UpdateClientHttpStatus);
        if (status != 200. || r.scalar(Op::UpdateClientNetworkError) != 0.) {
            if (status == 403. || status == 429.) r.action(Op::UpdateClientFailRateLimit);
            else r.action(Op::UpdateClientFailNetwork);
            return true;
        }
        if (!r.flag(Op::UpdateClientFinalApiHost) && !r.flag(Op::UpdateClientFinalTrusted)) {
            r.action(Op::UpdateClientFailRedirect);
            return true;
        }
        try {
            r.action(Op::UpdateClientInvokeDone);
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) == 7.) throw;
            r.action(Op::ClearException);
            r.action(Op::UpdateClientFailDoneException);
        }
        return true;
    }
    case WorkflowMethod::UpdateClientCheck:
        if (r.flag(Op::UpdateClientBusy)) return true;
        r.action(Op::UpdateClientSetBusy, {1.});
        r.action(Op::UpdateClientAssignCurrent);
        r.action(Op::UpdateClientAssignPreviews, {a[0]});
        r.action(Op::UpdateClientClearReleases);
        r.action(Op::UpdateClientFirstPage);
        r.action(Op::UpdateClientGetPageNested);
        return true;
    case WorkflowMethod::UpdateClientGetPage:
        r.action(Op::UpdateClientRequestPage);
        return true;
    case WorkflowMethod::UpdateClientPageReply: {
        r.action(Op::UpdateClientParseReleasePage);
        if (!r.flag(Op::UpdateClientPageParseOk) || !r.flag(Op::UpdateClientPageArray)) {
            failOp(r, Op::UpdateClientThrow, 0.);
        }
        r.action(Op::UpdateClientReadPageEntries);
        const int n = int(r.scalar(Op::UpdateClientPageEntryCount));
        for (int i = 0; i < n; ++i) r.action(Op::UpdateClientAppendPageEntry, {double(i)});
        if (n == 100 && r.scalar(Op::UpdateClientPageNumber) < 10.) {
            r.action(Op::UpdateClientNextPage);
            r.action(Op::UpdateClientGetPageNested);
            return true;
        }
        r.action(Op::UpdateClientFilterReleases);
        r.action(Op::UpdateClientSetBusy, {0.});
        r.action(Op::UpdateClientEmitChecked);
        return true;
    }
    case WorkflowMethod::UpdateClientDownload:
        if (r.flag(Op::UpdateClientBusy)) return true;
        if (!r.flag(Op::UpdateClientReleaseInstallable) ||
            !r.flag(Op::UpdateClientReleasePackageTrusted) ||
            !r.flag(Op::UpdateClientReleaseChecksumsTrusted) ||
            r.scalar(Op::UpdateClientReleaseSize) > 4. * 1024. * 1024. * 1024.) {
            r.action(Op::UpdateClientEmitUnavailable);
            return true;
        }
        r.action(Op::UpdateClientAssignRelease);
        r.action(Op::UpdateClientAssignJob);
        r.action(Op::UpdateClientSetBusy, {1.});
        r.action(Op::UpdateClientRequestChecksums);
        return true;
    case WorkflowMethod::UpdateClientChecksumReply:
        r.action(Op::UpdateClientReadExpectedChecksum);
        if (!r.flag(Op::UpdateClientSelectedDigestEmpty) && !r.flag(Op::UpdateClientDigestMatches)) {
            failOp(r, Op::UpdateClientThrow, 1.);
        }
        r.action(Op::UpdateClientCreateOutput);
        if (!r.flag(Op::UpdateClientOpenOutput)) failOp(r, Op::UpdateClientThrow, 2.);
        r.action(Op::UpdateClientResetHash);
        r.action(Op::UpdateClientRequestPackage);
        return true;
    case WorkflowMethod::UpdateClientPackageReply:
        if (!r.flag(Op::UpdateClientReceivedSizeMatches) ||
            !r.flag(Op::UpdateClientPackageHashMatches)) {
            failOp(r, Op::UpdateClientThrow, 3.);
        }
        if (!r.flag(Op::UpdateClientCommitOutput)) failOp(r, Op::UpdateClientThrow, 4.);
        r.action(Op::UpdateClientDeleteOutput);
        r.action(Op::UpdateClientResetOutput);
        r.action(Op::UpdateClientSetBusy, {0.});
        r.action(Op::UpdateClientEmitDownloaded);
        return true;
    case WorkflowMethod::UpdateClientTimeout:
        r.action(Op::UpdateClientFailTimeout);
        return true;

    // WorkshopFiles
    case WorkflowMethod::WorkshopRoot:
        if (r.flag(Op::WorkshopBundledEngineExists)) r.action(Op::WorkshopReturnBundledRoot);
        else r.action(Op::WorkshopReturnOriginalRoot);
        return true;
    case WorkflowMethod::WorkshopPython:
        r.action(Op::WorkshopResolveEngineRoot);
        for (int i = 0; i < 2; ++i) {
            if (r.flag(Op::WorkshopPythonPathExists, {double(i)})) {
                r.action(Op::WorkshopReturnPythonPath, {double(i)});
                break;
            }
        }
        return true;
    case WorkflowMethod::WorkshopEnvironment:
        for (int i = 0; i < 3; ++i) r.action(Op::WorkshopInsertEnvironment, {double(i)});
        for (int i = 0; i < 4; ++i) r.action(Op::WorkshopRemoveEnvironment, {double(i)});
        return true;
    case WorkflowMethod::WorkshopManage: {
        r.action(Op::WorkshopFileResolveRuntime);
        if (r.flag(Op::WorkshopFilePythonEmpty)) failOp(r, Op::WorkshopFileFailure, 0.);
        r.action(Op::WorkshopFileSetEnvironment);
        r.action(Op::WorkshopFileSetWorkingDirectory);
        r.action(Op::WorkshopFileStartManager);
        if (!r.flag(Op::WorkshopFileWaitStarted, {10000.})) failOp(r, Op::WorkshopFileFailure, 1.);
        r.action(Op::WorkshopFileWriteManagerRequest);
        r.action(Op::WorkshopFileCloseWriteChannel);
        const double timeout = r.flag(Op::WorkshopFileLibraryRequest) ? 180000. : 60000.;
        if (!r.flag(Op::WorkshopFileWaitFinished, {timeout})) {
            r.action(Op::WorkshopFileKillProcess);
            r.action(Op::WorkshopFileWaitFinishedIgnored, {3000.});
            failOp(r, Op::WorkshopFileFailure, 2.);
        }
        r.action(Op::WorkshopFileReadResponse);
        if (r.scalar(Op::WorkshopFileExitCode) != 0. || !r.flag(Op::WorkshopFileReplyOk)) {
            failOp(r, Op::WorkshopFileFailure, 3.);
        }
        r.action(Op::WorkshopFileReturnData);
        return true;
    }
    case WorkflowMethod::WorkshopFileStop:
        if (r.flag(Op::WorkshopFileHasProcess) && r.flag(Op::WorkshopFileProcessRunning)) {
            r.action(Op::WorkshopFileKillProcess);
            r.action(Op::WorkshopFileWaitFinishedIgnored, {3000.});
        }
        r.action(Op::WorkshopFileResetPid);
        r.action(Op::WorkshopFileClearBuffer);
        r.action(Op::WorkshopFileClearErrors);
        return true;
    case WorkflowMethod::WorkshopFileExchange:
        if (!r.flag(Op::WorkshopFileHasProcess)) r.action(Op::WorkshopFileCreateProcess);
        if (!r.flag(Op::WorkshopFileProcessRunning)) {
            r.action(Op::WorkshopFileClearBuffer);
            r.action(Op::WorkshopFileClearErrors);
            r.action(Op::WorkshopFileResolveRuntime);
            if (r.flag(Op::WorkshopFilePythonEmpty)) failOp(r, Op::WorkshopFileFailure, 0.);
            r.action(Op::WorkshopFileSetEnvironment);
            r.action(Op::WorkshopFileSetWorkingDirectory);
            r.action(Op::WorkshopFileStartPersistentManager);
            if (!r.flag(Op::WorkshopFileWaitStarted, {10000.})) {
                failOp(r, Op::WorkshopFileFailure, 1.);
            }
            r.action(Op::WorkshopFileRememberPid);
        }
        r.action(Op::WorkshopFileAssignRequestIdentity);
        r.action(Op::WorkshopFileEncodePayload);
        if (!r.flag(Op::WorkshopFileWritePayload)) failOp(r, Op::WorkshopFileFailure, 4.);
        r.action(Op::WorkshopFileWaitWritten, {1000.});
        r.action(Op::WorkshopFileStartTimer);
        while (r.scalar(Op::WorkshopFileElapsed) < 60000.) {
            r.action(Op::WorkshopFileReadStderr);
            r.action(Op::WorkshopFileTrimStderr, {65536.});
            r.action(Op::WorkshopFileReadStdout);
            if (r.scalar(Op::WorkshopFileBufferSize) > 16. * 1024. * 1024.) {
                failOp(r, Op::WorkshopFileFailure, 5.);
            }
            if (r.scalar(Op::WorkshopFileNewline) >= 0.) {
                r.action(Op::WorkshopFileParseReply);
                r.action(Op::WorkshopFileConsumeLine);
                if (!r.flag(Op::WorkshopFileReplyIdentityMatches) ||
                    r.scalar(Op::WorkshopFileManagerProtocol) != 1.) {
                    failOp(r, Op::WorkshopFileFailure, 6.);
                }
                if (!r.flag(Op::WorkshopFileReplyOk)) failOp(r, Op::WorkshopFileFailure, 7.);
                r.action(Op::WorkshopFileReturnData);
                return true;
            }
            if (!r.flag(Op::WorkshopFileProcessRunning)) failOp(r, Op::WorkshopFileFailure, 8.);
            r.action(Op::WorkshopFileWaitReadyRead, {15.});
        }
        failOp(r, Op::WorkshopFileFailure, 2.);
    case WorkflowMethod::WorkshopFileCommand:
        try {
            r.action(Op::WorkshopFileExchangeNested);
        } catch (const HostError &) {
            r.action(Op::WorkshopFileStopNested);
            throw;
        }
        return true;

    // WorkshopState
    case WorkflowMethod::WorkshopFinite: {
        if (!r.flag(Op::WorkshopValueDouble)) failOp(r, Op::WorkshopStateFailure, 0.);
        const double number = r.scalar(Op::WorkshopValueNumber);
        if (!std::isfinite(number)) failOp(r, Op::WorkshopStateFailure, 0.);
        out[0] = number;
        return true;
    }
    case WorkflowMethod::WorkshopBoolean:
        if (!r.flag(Op::WorkshopValueBool)) failOp(r, Op::WorkshopStateFailure, 1.);
        out = r.call(Op::WorkshopValueBoolean);
        return true;
    case WorkflowMethod::WorkshopPercentile: {
        const size_t n = size_t(r.scalar(Op::WorkshopSampleCount));
        if (n == 0) return true;
        r.action(Op::WorkshopSortSamples);
        out = r.call(Op::WorkshopSampleAt,
                     {(std::min)(std::ceil(double(n) * a[0]) - 1., double(n - 1))});
        return true;
    }
    case WorkflowMethod::WorkshopCombatState: {
        const double now = r.scalar(Op::WorkshopHostNow);
        r.action(Op::WorkshopLoadParty);
        const int n = int(r.scalar(Op::WorkshopPartyCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::WorkshopSelectCharacter, {double(i)});
            r.action(Op::WorkshopCharacterSnapshot);
            for (int j = 0; j < 9; ++j) {
                const double t = r.scalar(Op::WorkshopCharacterTime, {double(j)});
                r.action(Op::WorkshopSnapshotTime, {double(j), t < 0. ? -1. : now - t});
            }
            r.action(Op::WorkshopAppendCharacter);
        }
        const int fc = int(r.scalar(Op::WorkshopFreezeCount));
        for (int i = 0; i < fc; ++i) r.action(Op::WorkshopAppendFreezeSnapshot, {double(i), now});
        const double start = r.scalar(Op::WorkshopCombatStart);
        r.action(Op::WorkshopReturnCombatState, {start < 0. ? -1. : now - start});
        return true;
    }
    case WorkflowMethod::WorkshopApplyState: {
        r.action(Op::WorkshopLoadParty);
        r.action(Op::WorkshopLoadCharacterValues);
        const int n = int(r.scalar(Op::WorkshopCharacterValueCount));
        const int party = int(r.scalar(Op::WorkshopPartyCount));
        if (n != party) failOp(r, Op::WorkshopStateFailure, 2.);
        const double now = r.scalar(Op::WorkshopHostNow);
        for (int i = 0; i < n; ++i) {
            r.action(Op::WorkshopSelectCharacterValue, {double(i)});
            const double index = r.scalar(Op::WorkshopReadFiniteIndex);
            bool found = false;
            for (int j = 0; j < party; ++j) {
                if (r.scalar(Op::WorkshopPartyIndex, {double(j)}) == index) {
                    r.action(Op::WorkshopSelectCharacter, {double(j)});
                    found = true;
                    break;
                }
            }
            if (!found || r.flag(Op::WorkshopIndexSeen, {index})) {
                failOp(r, Op::WorkshopStateFailure, 3.);
            }
            r.action(Op::WorkshopMarkIndex, {index});
            r.action(Op::WorkshopCopyCharacterState);
            r.action(Op::WorkshopReadRole);
            if (!r.flag(Op::WorkshopRoleValid)) failOp(r, Op::WorkshopStateFailure, 4.);
            r.action(Op::WorkshopAssignRole);
            for (int j = 0; j < 3; ++j) r.action(Op::WorkshopReadStateFlag, {double(j)});
            const double con = r.scalar(Op::WorkshopReadConcerto);
            if (con < 0. || con > 1. || std::isnan(con)) failOp(r, Op::WorkshopStateFailure, 5.);
            const double buff = r.scalar(Op::WorkshopReadBuffTime);
            if (buff < 0. || buff > 86400. || std::isnan(buff)) failOp(r, Op::WorkshopStateFailure, 6.);
            for (int j = 0; j < 9; ++j) {
                const double age = r.scalar(Op::WorkshopReadStateAge, {double(j)});
                r.action(Op::WorkshopAssignStateTime, {double(j), age < 0. ? -1. : now - age});
            }
            r.action(Op::WorkshopPrepareCharacter);
            r.action(Op::WorkshopPrepareCheckFlag);
        }
        r.action(Op::WorkshopLoadFreezeValues);
        const int fn = int(r.scalar(Op::WorkshopFreezeValueCount));
        if (fn > 2048) failOp(r, Op::WorkshopStateFailure, 7.);
        for (int i = 0; i < fn; ++i) {
            r.action(Op::WorkshopSelectFreezeValue, {double(i)});
            const double age = r.scalar(Op::WorkshopReadFreezeNumber, {0.});
            const double duration = r.scalar(Op::WorkshopReadFreezeNumber, {1.});
            const double threshold = r.scalar(Op::WorkshopReadFreezeNumber, {2.});
            if (duration < 0. || duration > 600. || std::isnan(duration)) {
                failOp(r, Op::WorkshopStateFailure, 8.);
            }
            r.action(Op::WorkshopPrepareFreeze, {now, now - age, duration, threshold});
        }
        const double age = r.scalar(Op::WorkshopReadCombatAge);
        r.action(Op::WorkshopReadInLiberation);
        for (int i = 0; i < party; ++i) r.action(Op::WorkshopCommitCharacter, {double(i)});
        r.action(Op::WorkshopCommitFreezes);
        r.action(Op::WorkshopCommitCombatStart, {age < 0. ? -1. : now - age});
        r.action(Op::WorkshopCommitInLiberation);
        return true;
    }
    case WorkflowMethod::WorkshopValidateHandshake:
        if (!r.flag(Op::WorkshopHelloReady) || r.scalar(Op::WorkshopHelloProtocol) != 2. ||
            r.scalar(Op::WorkshopHelloApi) != 1.) {
            failOp(r, Op::WorkshopStateFailure, 9.);
        }
        r.action(Op::WorkshopReadCapabilities);
        for (int i = 0; i < 6; ++i) {
            if (!r.flag(Op::WorkshopHasCapability, {double(i)})) {
                failOp(r, Op::WorkshopStateFailure, 10.);
            }
        }
        return true;

    // WorkshopRuntime
    case WorkflowMethod::WorkshopStop: {
        if (r.flag(Op::WorkshopProcessRunning)) {
            r.action(Op::WorkshopKillProcess);
            r.action(Op::WorkshopWaitFinishedIgnored, {2000.});
        }
        if (r.flag(Op::WorkshopMappedPresent)) r.action(Op::WorkshopUnmapImage);
        if (r.flag(Op::WorkshopMappingPresent)) r.action(Op::WorkshopCloseMapping);
        r.action(Op::WorkshopResetMappedPointer);
        r.action(Op::WorkshopResetMappingHandle);
        r.action(Op::WorkshopSetLoaded, {0.});
        const int n = int(r.scalar(Op::WorkshopOriginalPolicyCount));
        for (int i = 0; i < n; ++i) r.action(Op::WorkshopRestoreOriginalPolicy, {double(i)});
        r.action(Op::WorkshopClearOriginalPolicies);
        r.action(Op::WorkshopClearHealerOverrides);
        r.action(Op::WorkshopClearShortOverrides);
        r.action(Op::WorkshopClearBuffer);
        r.action(Op::WorkshopClearErrors);
        r.action(Op::WorkshopResetFrameSequence);
        r.action(Op::WorkshopResetFrameSize);
        r.action(Op::WorkshopResetLastFrameTime);
        return true;
    }
    case WorkflowMethod::WorkshopWrite:
        r.action(Op::WorkshopEncodeMessage);
        if (!r.flag(Op::WorkshopWriteMessage)) failOp(r, Op::WorkshopRuntimeFailure, 0.);
        r.action(Op::WorkshopWaitWritten, {1000.});
        return true;
    case WorkflowMethod::WorkshopRpc:
        workshopRpc(r);
        return true;
    case WorkflowMethod::WorkshopReceive:
        workshopReceive(r, a[0]);
        return true;
    case WorkflowMethod::WorkshopStart:
        workshopStart(r);
        return true;
    case WorkflowMethod::WorkshopCall:
        workshopCall(r);
        return true;
    case WorkflowMethod::WorkshopSync:
        workshopSync(r);
        return true;
    case WorkflowMethod::WorkshopReport:
        r.action(Op::WorkshopPublishTelemetry);
        return true;
    case WorkflowMethod::WorkshopReset:
        r.action(Op::WorkshopStartNested);
        r.action(Op::WorkshopCallReset);
        r.action(Op::WorkshopSyncNested);
        return true;
    case WorkflowMethod::WorkshopCombatEnd:
        if (r.flag(Op::WorkshopLoaded)) {
            r.action(Op::WorkshopCallEnd);
            r.action(Op::WorkshopSyncNested);
        }
        return true;
    case WorkflowMethod::WorkshopPerform:
        r.action(Op::WorkshopStartNested);
        r.action(Op::WorkshopCallPerform);
        r.action(Op::WorkshopSyncNested);
        if (r.flag(Op::WorkshopResultInterrupted)) failOp(r, Op::WorkshopRuntimeFailure, 15.);
        out[0] = 1.;
        return true;
    case WorkflowMethod::WorkshopPriority:
        r.action(Op::WorkshopStartNested);
        r.action(Op::WorkshopCallPriority, {a[0], a[1]});
        if (r.flag(Op::WorkshopResultInterrupted)) failOp(r, Op::WorkshopRuntimeFailure, 15.);
        if (!r.flag(Op::WorkshopPriorityNumber)) failOp(r, Op::WorkshopRuntimeFailure, 16.);
        r.action(Op::WorkshopSyncNested);
        out = r.call(Op::WorkshopPriorityInteger);
        return true;
    case WorkflowMethod::WorkshopSkipsCombatCheck:
        r.action(Op::WorkshopStartNested);
        r.action(Op::WorkshopCallPolicy);
        if (r.flag(Op::WorkshopResultInterrupted)) failOp(r, Op::WorkshopRuntimeFailure, 15.);
        if (!r.flag(Op::WorkshopSkipCheckBool)) failOp(r, Op::WorkshopRuntimeFailure, 17.);
        r.action(Op::WorkshopSyncNested);
        out = r.call(Op::WorkshopSkipCheckValue);
        return true;
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
