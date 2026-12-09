#include "engine_abi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace {

using Op = okww::rust::EngineOp;
using Method = okww::rust::EngineMethod;

constexpr int32_t kHostError = -1;
constexpr int32_t kInvalidAction = -3;

enum class Command : int32_t {
    Catalog = 0,
    Pause = 1,
    Shutdown = 2,
    StopTask = 3,
    Start = 4,
    TaskConfig = 5,
    GlobalConfig = 6,
    ResetConfig = 7,
    Trigger = 8,
    TeamCode = 9,
    TeamEditor = 10,
    TeamExport = 11,
    TeamCreate = 12,
    TeamDelete = 13,
    TeamSave = 14,
    TeamImport = 15,
    TeamMode = 16,
    TeamAllMode = 17,
    Script = 18,
    Team = 19,
    Unknown = 20,
};

Command parseCommand(std::string_view v) {
    if (v == "catalog") return Command::Catalog;
    if (v == "pause") return Command::Pause;
    if (v == "shutdown") return Command::Shutdown;
    if (v == "stop_task") return Command::StopTask;
    if (v == "start") return Command::Start;
    if (v == "task_config") return Command::TaskConfig;
    if (v == "global_config") return Command::GlobalConfig;
    if (v == "reset_config") return Command::ResetConfig;
    if (v == "trigger") return Command::Trigger;
    if (v == "team_code") return Command::TeamCode;
    if (v == "team_editor") return Command::TeamEditor;
    if (v == "team_export") return Command::TeamExport;
    if (v == "team_create") return Command::TeamCreate;
    if (v == "team_delete") return Command::TeamDelete;
    if (v == "team_save") return Command::TeamSave;
    if (v == "team_import") return Command::TeamImport;
    if (v == "team_mode") return Command::TeamMode;
    if (v == "team_all_mode") return Command::TeamAllMode;
    if (v.size() >= 7 && v.substr(0, 7) == "script_") return Command::Script;
    if (v.size() >= 5 && v.substr(0, 5) == "team_") return Command::Team;
    return Command::Unknown;
}

class EngineRunner {
public:
    explicit EngineRunner(const okww::rust::EngineHost &host) : host_(host) {}

    int32_t call(Op op, std::initializer_list<double> args, double &outVal) const {
        double out[3]{};
        const double *ptr = args.size() ? args.begin() : nullptr;
        if (host_.invoke(host_.context, static_cast<int32_t>(op), ptr, args.size(), out) == 1) {
            outVal = out[0];
            return 0;
        }
        return kHostError;
    }

    int32_t call(Op op, double &outVal) const { return call(op, {}, outVal); }

    int32_t action(Op op, std::initializer_list<double> args = {}) const {
        double dummy = 0.;
        return call(op, args, dummy);
    }

    int32_t flag(Op op, std::initializer_list<double> args, bool &outFlag) const {
        double v = 0.;
        const int32_t err = call(op, args, v);
        if (err != 0) return err;
        outFlag = (v != 0.);
        return 0;
    }

    int32_t flag(Op op, bool &outFlag) const { return flag(op, {}, outFlag); }

    int32_t now(double &outNow) const { return call(Op::Now, outNow); }

    int32_t fail(double reason) const {
        const int32_t err = action(Op::Error, {reason});
        if (err != 0) return err;
        return kHostError;
    }

    int32_t nativeAvailable(double source, bool &outAvailable) const {
        double countD = 0.;
        if (int32_t err = call(Op::NativeCount, countD)) return err;
        const size_t count = static_cast<size_t>(countD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::NativeSelect, {double(index)})) return err;
            bool matches = false;
            if (int32_t err = flag(Op::NativeMatches, {source}, matches)) return err;
            if (matches) {
                outAvailable = true;
                return 0;
            }
        }
        outAvailable = false;
        return 0;
    }

    int32_t resumeTriggers() const {
        if (int32_t err = action(Op::ReleaseInput)) return err;
        if (int32_t err = action(Op::LockLifecycle)) return err;
        int32_t bodyErr = [&]() -> int32_t {
            bool active = false;
            if (int32_t err = flag(Op::GateActive, active)) return err;
            if (!active) {
                if (int32_t err = action(Op::ThrowCancelled)) return err;
                return kHostError;
            }
            if (int32_t err = action(Op::SetForeground, {0.})) return err;
            return action(Op::SetCancelForeground, {0.});
        }();
        const int32_t unlockErr = action(Op::UnlockLifecycle);
        if (bodyErr != 0) return bodyErr;
        if (unlockErr != 0) return unlockErr;
        if (int32_t err = action(Op::ClearSelected)) return err;
        if (int32_t err = action(Op::ClearActiveTask)) return err;
        if (int32_t err = action(Op::ClearContextTask)) return err;
        if (int32_t err = action(Op::ClearOverrides)) return err;
        if (int32_t err = action(Op::ClearContextCombat)) return err;
        if (int32_t err = action(Op::ResetRunner)) return err;
        if (int32_t err = action(Op::CombatPending)) return err;
        if (int32_t err = action(Op::ClearLimit)) return err;
        if (int32_t err = action(Op::ClearNext)) return err;
        return action(Op::PostStatus);
    }

    int32_t cancelTask() const {
        if (int32_t err = action(Op::SetStoppedFailure)) return err;
        if (int32_t err = action(Op::RecordResult, {0.})) return err;
        if (int32_t err = action(Op::SetResultRecorded, {1.})) return err;
        if (int32_t err = resumeTriggers()) return err;
        return action(Op::LogStopped);
    }

    int32_t runLoop() const {
        double lastStatus = 0.;
        for (;;) {
            if (int32_t err = action(Op::Checkpoint)) return err;
            bool hasSel = false, cancelFg = false;
            if (int32_t err = flag(Op::HasSelected, hasSel)) return err;
            if (hasSel) {
                if (int32_t err = flag(Op::CancelForeground, cancelFg)) return err;
                if (cancelFg) {
                    if (int32_t err = cancelTask()) return err;
                }
            }
            if (int32_t err = action(Op::Refresh)) return err;
            double countD = 0.;
            if (int32_t err = call(Op::TaskCount, countD)) return err;
            const size_t count = static_cast<size_t>(countD);
            for (size_t index = 0; index < count; ++index) {
                if (int32_t err = action(Op::SelectTask, {double(index)})) return err;
                if (int32_t err = flag(Op::HasSelected, hasSel)) return err;
                if (hasSel) {
                    bool taskSel = false;
                    if (int32_t err = flag(Op::TaskSelected, taskSel)) return err;
                    if (!taskSel) continue;
                } else {
                    bool taskTrig = false;
                    if (int32_t err = flag(Op::TaskTrigger, taskTrig)) return err;
                    if (!taskTrig) continue;
                    bool taskCust = false;
                    if (int32_t err = flag(Op::TaskCustom, taskCust)) return err;
                    bool disabled = false;
                    if (taskCust) {
                        bool ct = false, se = false;
                        if (int32_t err = flag(Op::CustomTrigger, ct)) return err;
                        if (ct) {
                            if (int32_t err = flag(Op::ScriptEnabled, se)) return err;
                        }
                        disabled = !ct || !se;
                    } else {
                        bool pe = false;
                        if (int32_t err = flag(Op::ProfileEnabled, {0.}, pe)) return err;
                        disabled = !pe;
                    }
                    if (disabled) continue;
                }
                double tNow = 0., tNext = 0.;
                if (int32_t err = now(tNow)) return err;
                if (int32_t err = call(Op::NextTime, tNext)) return err;
                if (tNow < tNext) continue;

                if (int32_t err = action(Op::SetTaskContext)) return err;
                if (int32_t err = action(Op::SetTaskRunning, {1.})) return err;
                bool handled = false;
                if (int32_t err = flag(Op::RunTask, handled); err != 0) {
                    double kind = 0.;
                    if (int32_t kerr = call(Op::ExceptionKind, kind)) return kerr;
                    const int32_t ikind = static_cast<int32_t>(kind);
                    if (ikind == 1) {
                        bool gate = false, cf = false;
                        if (int32_t e = flag(Op::GateActive, gate)) return e;
                        if (gate) {
                            if (int32_t e = flag(Op::CancelForeground, cf)) return e;
                        }
                        if (!gate || !cf) return err;
                        if (int32_t e = action(Op::ClearException)) return e;
                        if (int32_t e = action(Op::SetTaskRunning, {0.})) return e;
                        if (int32_t e = cancelTask()) return e;
                        break;
                    } else if (ikind == 2) {
                        bool autoCombat = false, pe = false;
                        if (int32_t e = flag(Op::TaskAutoCombat, autoCombat)) return e;
                        if (autoCombat) {
                            if (int32_t e = flag(Op::ProfileEnabled, {1.}, pe)) return e;
                        }
                        if (!autoCombat || pe) return err;
                        if (int32_t e = action(Op::ClearException)) return e;
                        if (int32_t e = action(Op::ReleaseInput)) return e;
                        if (int32_t e = action(Op::LogException)) return e;
                        handled = false;
                    } else {
                        return err;
                    }
                }
                if (int32_t err = action(Op::SetTaskRunning, {0.})) return err;
                double tAfter = 0., tInt = 0.;
                if (int32_t err = now(tAfter)) return err;
                if (int32_t err = call(Op::TaskInterval, tInt)) return err;
                if (int32_t err = action(Op::SetNextTime, {tAfter + tInt})) return err;
                bool isTrigger = false;
                if (int32_t err = flag(Op::TaskTrigger, isTrigger)) return err;
                if (!isTrigger) {
                    if (int32_t err = action(Op::Checkpoint)) return err;
                    if (int32_t err = action(Op::ReleaseInput)) return err;
                    bool exitOpt = false;
                    if (int32_t err = flag(Op::ExitOption, exitOpt)) return err;
                    bool doExit = exitOpt;
                    if (!doExit) {
                        bool cust = false;
                        if (int32_t err = flag(Op::TaskCustom, cust)) return err;
                        if (!cust) {
                            bool exitProf = false;
                            if (int32_t err = flag(Op::ExitProfile, exitProf)) return err;
                            doExit = exitProf;
                        }
                    }
                    if (int32_t err = action(Op::SetExitAfter, {doExit ? 1. : 0.})) return err;
                    if (int32_t err = action(Op::RecordResult, {1.})) return err;
                    if (int32_t err = action(Op::SetResultRecorded, {1.})) return err;
                    if (int32_t err = action(Op::TaskDone)) return err;
                    if (int32_t err = action(Op::CompletionNameReset)) return err;
                    double catCountD = 0.;
                    if (int32_t err = call(Op::CatalogCount, catCountD)) return err;
                    const size_t names = static_cast<size_t>(catCountD);
                    for (size_t name = 0; name < names; ++name) {
                        if (int32_t err = action(Op::SelectCatalog, {double(name)})) return err;
                        bool catSel = false;
                        if (int32_t err = flag(Op::CatalogSelected, catSel)) return err;
                        if (catSel) {
                            if (int32_t err = action(Op::CompletionNameSet)) return err;
                        }
                    }
                    if (int32_t err = action(Op::NotifyDone)) return err;
                    if (doExit) {
                        if (int32_t err = action(Op::SetCompleted, {1.})) return err;
                        if (int32_t err = action(Op::StopGate)) return err;
                        break;
                    }
                    if (int32_t err = resumeTriggers()) return err;
                    if (int32_t err = action(Op::LogCompleted)) return err;
                    break;
                }
                if (handled) break;
            }
            double tPost = 0.;
            if (int32_t err = now(tPost)) return err;
            if (tPost - lastStatus > 0.25) {
                if (int32_t err = action(Op::PostStatusSelected)) return err;
                if (int32_t err = now(lastStatus)) return err;
            }
            double trigInt = 0.;
            if (int32_t err = call(Op::TriggerInterval, trigInt)) return err;
            const double interval = std::clamp(trigInt, 1., 60000.) / 1000.;
            if (int32_t err = action(Op::Wait, {interval})) return err;
        }
    }

    int32_t scriptIterations(bool &outHandled) const {
        bool trigger = false;
        if (int32_t err = flag(Op::ScriptTrigger, trigger)) return err;
        double repeatD = 0.;
        if (int32_t err = call(Op::ScriptRepeat, repeatD)) return err;
        const int32_t repeat = std::clamp(static_cast<int32_t>(repeatD), 1, 1'000'000);
        bool scriptCont = false;
        if (!trigger) {
            if (int32_t err = flag(Op::ScriptContinuous, scriptCont)) return err;
        }
        const bool continuous = !trigger && scriptCont;
        bool handled = false;
        uint64_t iteration = 0;
        while (trigger ? (iteration < 1) : (continuous || iteration < static_cast<uint64_t>(repeat))) {
            if (int32_t err = action(Op::Checkpoint)) return err;
            const uint64_t next = iteration + 1;
            const double low = static_cast<double>(static_cast<uint32_t>(next));
            const double high = static_cast<double>(next >> 32);
            if (!trigger) {
                if (int32_t err = action(Op::ScriptProgress,
                        {double(iteration), double(repeat), continuous ? 1. : 0., low, high})) {
                    return err;
                }
                bool hasInfo = false;
                if (int32_t err = flag(Op::HasInfo, hasInfo)) return err;
                if (hasInfo) {
                    if (int32_t err = action(Op::ScriptInfo,
                            {low, high, continuous ? 1. : 0., double(repeat)})) {
                        return err;
                    }
                }
            }
            bool runVal = false;
            if (int32_t err = flag(Op::ScriptRun, {trigger ? 1. : 0.}, runVal); err != 0) {
                double kind = 0.;
                if (int32_t e = call(Op::ExceptionKind, kind)) return e;
                if (kind != 4.) return err;
                if (int32_t e = action(Op::ClearException)) return e;
                bool hasInfo = false;
                if (int32_t e = flag(Op::HasInfo, hasInfo)) return e;
                if (hasInfo) {
                    if (int32_t e = action(Op::ScriptDisabledInfo)) return e;
                }
                outHandled = false;
                return 0;
            }
            handled = runVal || handled;
            iteration = next;
        }
        if (!trigger && !continuous) {
            if (int32_t err = action(Op::ScriptComplete, {double(repeat)})) return err;
        }
        outHandled = handled;
        return 0;
    }

    int32_t pause() const {
        if (int32_t err = action(Op::LockLifecycle)) return err;
        const int32_t bodyErr = [&]() -> int32_t {
            if (int32_t e = action(Op::ClearPending)) return e;
            if (int32_t e = action(Op::LaunchTimerStop)) return e;
            if (int32_t e = action(Op::StopGate)) return e;
            if (int32_t e = action(Op::GenerationZero)) return e;
            if (int32_t e = action(Op::SetPaused, {1.})) return e;
            if (int32_t e = action(Op::SetForeground, {0.})) return e;
            if (int32_t e = action(Op::SetCancelForeground, {0.})) return e;
            if (int32_t e = action(Op::BackendArm, {0.}); e != 0) {
                double kind = 0.;
                if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
                if (kind == 5.) return e;
                if (int32_t ce = action(Op::ClearException)) return ce;
                if (int32_t le = action(Op::LogException)) return le;
            }
            return 0;
        }();
        const int32_t unlockErr = action(Op::UnlockLifecycle);
        if (bodyErr != 0) return bodyErr;
        return unlockErr;
    }

    int32_t start() const {
        bool teamBusy = false, scriptsBusy = false;
        if (int32_t err = flag(Op::TeamBusy, teamBusy)) return err;
        if (teamBusy) return fail(0.);
        if (int32_t err = flag(Op::ScriptsBusy, scriptsBusy)) return err;
        if (scriptsBusy) return fail(1.);
        if (int32_t err = action(Op::ExitTimerStop)) return err;
        double limit = 0.;
        if (int32_t err = call(Op::LimitOption, limit)) return err;
        if (!std::isfinite(limit) || limit < 0. || limit > 604800.) return fail(2.);
        bool script = false;
        double scriptsCountD = 0.;
        if (int32_t err = call(Op::ScriptsCount, scriptsCountD)) return err;
        const size_t scriptsCount = static_cast<size_t>(scriptsCountD);
        for (size_t index = 0; index < scriptsCount; ++index) {
            if (int32_t err = action(Op::SelectScriptEntry, {double(index)})) return err;
            bool matches = false;
            if (int32_t err = flag(Op::ScriptMatches, matches)) return err;
            if (matches) {
                script = true;
                break;
            }
        }
        if (script) {
            bool supported = false;
            if (int32_t err = flag(Op::ScriptSupported, supported)) return err;
            if (!supported) return fail(3.);
        }
        bool hasReq = false;
        if (int32_t err = flag(Op::HasRequestedTask, hasReq)) return err;
        if (hasReq && !script) {
            bool avail = false;
            if (int32_t err = nativeAvailable(0., avail)) return err;
            if (!avail) return fail(4.);
        }
        if (!hasReq) {
            if (int32_t err = action(Op::ProfileCatalogLoad)) return err;
            double catCountD = 0.;
            if (int32_t err = call(Op::CatalogCount, catCountD)) return err;
            const size_t catCount = static_cast<size_t>(catCountD);
            for (size_t index = 0; index < catCount; ++index) {
                if (int32_t err = action(Op::SelectCatalog, {double(index)})) return err;
                bool trig = false, en = false, rem = false, avail = false;
                if (int32_t err = flag(Op::CatalogTrigger, trig)) return err;
                if (!trig) continue;
                if (int32_t err = flag(Op::CatalogEnabled, en)) return err;
                if (!en) continue;
                if (int32_t err = flag(Op::CatalogRemoteReset, rem)) return err;
                if (rem) continue;
                if (int32_t err = nativeAvailable(1., avail)) return err;
                if (!avail) return fail(5.);
            }
        }
        if (int32_t err = action(Op::Pause)) return err;
        if (int32_t err = action(Op::Preload)) return err;
        if (int32_t err = action(Op::PendingTaskSet)) return err;
        bool hasReq2 = false;
        if (int32_t err = flag(Op::HasRequestedTask, hasReq2)) return err;
        if (int32_t err = action(Op::SetForeground, {hasReq2 ? 1. : 0.})) return err;
        if (int32_t err = action(Op::PendingOptionsSet)) return err;
        if (int32_t err = action(Op::PendingSnapshotSet)) return err;
        if (int32_t err = action(Op::TryLaunch)) return err;
        bool hasPending = false;
        if (int32_t err = flag(Op::HasPending, hasPending)) return err;
        if (hasPending) {
            if (int32_t err = action(Op::LaunchTimerStart)) return err;
        }
        return 0;
    }

    int32_t tryLaunch() const {
        bool hasPending = false, finished = false;
        if (int32_t err = flag(Op::HasPending, hasPending)) return err;
        if (!hasPending) return 0;
        if (int32_t err = flag(Op::WorkerFinished, finished)) return err;
        if (!finished) return 0;
        bool joinable = false;
        if (int32_t err = flag(Op::WorkerJoinable, joinable)) return err;
        if (joinable) {
            if (int32_t err = action(Op::JoinWorker)) return err;
        }
        if (int32_t err = action(Op::CopyLaunchTask)) return err;
        if (int32_t err = action(Op::ClearPending)) return err;
        if (int32_t err = action(Op::LaunchTimerStop)) return err;
        if (int32_t err = action(Op::SetPaused, {0.})) return err;
        if (int32_t err = action(Op::StartGate)) return err;
        if (int32_t err = action(Op::GenerationEpoch)) return err;
        if (int32_t err = action(Op::SetWorkerFinished, {0.})) return err;
        if (int32_t err = action(Op::ScriptFlagsClear)) return err;
        double pendingScriptsD = 0.;
        if (int32_t err = call(Op::PendingScriptsCount, pendingScriptsD)) return err;
        const size_t count = static_cast<size_t>(pendingScriptsD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::PendingSelectScript, {double(index)})) return err;
            if (int32_t err = action(Op::StoreScriptFlag)) return err;
        }
        if (int32_t err = action(Op::SpawnWorker); err != 0) {
            (void)action(Op::SetWorkerFinished, {1.});
            (void)action(Op::StopGate);
            (void)action(Op::SetPaused, {1.});
            return err;
        }
        return 0;
    }

    int32_t destroy() const {
        if (int32_t err = action(Op::Pause)) return err;
        bool wj = false, mj = false;
        if (int32_t err = flag(Op::WorkerJoinable, wj)) return err;
        if (wj) {
            if (int32_t err = action(Op::JoinWorker)) return err;
        }
        if (int32_t err = flag(Op::ModelJoinable, mj)) return err;
        if (mj) {
            if (int32_t err = action(Op::JoinModel)) return err;
        }
        return action(Op::NotificationsStop);
    }

    int32_t notify() const {
        if (int32_t err = action(Op::LoadNotificationConfig)) return err;
        bool sys = false;
        if (int32_t err = flag(Op::SystemNotification, sys)) return err;
        if (sys) {
            if (int32_t err = action(Op::EmitNotification)) return err;
        }
        return action(Op::SubmitNotification);
    }

    int32_t postStatus() const {
        bool gen = false;
        if (int32_t err = flag(Op::GenerationMatches, gen)) return err;
        if (gen) {
            bool fg = false;
            if (int32_t err = flag(Op::Foreground, fg)) return err;
            if (int32_t err = action(Op::BuildStatus, {fg ? 1. : 0.})) return err;
            if (int32_t err = action(Op::EmitStatus)) return err;
        }
        return 0;
    }

    int32_t load() const {
        if (int32_t err = action(Op::Preload)) return err;
        if (int32_t err = action(Op::LogReady)) return err;
        bool td = false, id = false;
        if (int32_t err = flag(Op::TasksDirectory, td)) return err;
        if (!td) {
            if (int32_t err = flag(Op::ImportsDirectory, id)) return err;
        }
        if (td || id) {
            if (int32_t err = action(Op::SetLoadingScripts, {1.})) return err;
            if (int32_t err = action(Op::ScanScripts)) return err;
        } else {
            if (int32_t err = action(Op::EmitReady)) return err;
        }
        return 0;
    }

    int32_t beginPreload() const {
        bool mj = false;
        if (int32_t err = flag(Op::ModelJoinable, mj)) return err;
        if (mj) return 0;
        return action(Op::SpawnModel);
    }

    int32_t loadModels() const {
        if (int32_t err = action(Op::StartModelTimer)) return err;
        const int32_t bodyErr = [&]() -> int32_t {
            if (int32_t e = action(Op::CreateTemplates)) return e;
            if (int32_t e = action(Op::DefaultModelPath)) return e;
            bool exists = false;
            if (int32_t e = flag(Op::ModelExists, exists)) return e;
            if (!exists) {
                if (int32_t e = action(Op::FallbackModelPath)) return e;
            }
            if (int32_t e = action(Op::CreateOcr)) return e;
            if (int32_t e = action(Op::CreateEcho)) return e;
            return action(Op::LogModelsReady);
        }();
        if (bodyErr != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return bodyErr;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::SetModelError)) return e;
            if (int32_t e = action(Op::LogModelError)) return e;
        }
        return action(Op::SetModelsReady, {1.});
    }

    int32_t catalog() const {
        if (int32_t err = action(Op::CatalogProfileLoad)) return err;
        double countD = 0.;
        if (int32_t err = call(Op::CatalogCount, countD)) return err;
        const size_t count = static_cast<size_t>(countD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::SelectCatalog, {double(index)})) return err;
            bool supported = false;
            if (int32_t err = nativeAvailable(1., supported)) return err;
            if (int32_t err = action(Op::CatalogSetSupported, {supported ? 1. : 0.})) return err;
            if (!supported) {
                if (int32_t err = action(Op::CatalogUnsupportedDescription)) return err;
                if (int32_t err = action(Op::CatalogUnsupportedName)) return err;
            }
            if (int32_t err = action(Op::CatalogAppendTask)) return err;
        }
        double scriptsD = 0.;
        if (int32_t err = call(Op::ScriptsCount, scriptsD)) return err;
        const size_t scripts = static_cast<size_t>(scriptsD);
        for (size_t index = 0; index < scripts; ++index) {
            if (int32_t err = action(Op::SelectScriptEntry, {double(index)})) return err;
            if (int32_t err = action(Op::ScriptRemoveSource)) return err;
            if (int32_t err = action(Op::CatalogAppendScript)) return err;
        }
        if (int32_t err = action(Op::CatalogStoreTasks)) return err;
        if (int32_t err = action(Op::CatalogStoreScripts)) return err;
        if (int32_t err = action(Op::CatalogStoreTemplates)) return err;
        bool teamBusy = false;
        if (int32_t err = flag(Op::TeamBusy, teamBusy)) return err;
        return action(teamBusy ? Op::CatalogSnapshotTeams : Op::CatalogLiveTeams);
    }

    int32_t status() const {
        if (int32_t err = action(Op::ProfileCatalogLoad)) return err;
        double countD = 0.;
        if (int32_t err = call(Op::CatalogCount, countD)) return err;
        const size_t count = static_cast<size_t>(countD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::SelectCatalog, {double(index)})) return err;
            if (int32_t err = action(Op::AppendCatalogState)) return err;
        }
        double scriptsD = 0.;
        if (int32_t err = call(Op::ScriptsCount, scriptsD)) return err;
        const size_t scripts = static_cast<size_t>(scriptsD);
        for (size_t index = 0; index < scripts; ++index) {
            if (int32_t err = action(Op::SelectScriptEntry, {double(index)})) return err;
            if (int32_t err = action(Op::AppendScriptState)) return err;
        }
        return action(Op::BuildStatusResult);
    }

    int32_t teamEditGuard() const {
        bool paused = false, finished = false, hasPending = false;
        if (int32_t err = flag(Op::Paused, paused)) return err;
        if (paused) {
            if (int32_t err = flag(Op::WorkerFinished, finished)) return err;
        }
        if (paused && finished) {
            if (int32_t err = flag(Op::HasPending, hasPending)) return err;
        }
        if (!paused || !finished || hasPending) return fail(7.);
        bool joinable = false;
        if (int32_t err = flag(Op::WorkerJoinable, joinable)) return err;
        if (joinable) return action(Op::JoinWorker);
        return 0;
    }

    int32_t commandBody(bool &outEmit) const {
        double cmdD = 0.;
        if (int32_t err = call(Op::RequestCommand, cmdD)) return err;
        const int32_t icmd = static_cast<int32_t>(cmdD);
        if (icmd < 0 || icmd > 20) return kInvalidAction;
        const Command cmd = static_cast<Command>(icmd);
        switch (cmd) {
        case Command::TeamMode:
        case Command::TeamAllMode:
        case Command::TeamImport:
            if (int32_t err = action(Op::SwitchTeam)) return err;
            outEmit = false;
            return 0;
        case Command::Script:
            if (int32_t err = action(Op::ScriptCommand)) return err;
            outEmit = false;
            return 0;
        case Command::Catalog:
            if (int32_t err = action(Op::ResultCatalog)) return err;
            break;
        case Command::Pause:
        case Command::Shutdown:
            if (int32_t err = action(Op::Pause)) return err;
            if (int32_t err = action(Op::ResultStatus, {0.})) return err;
            break;
        case Command::StopTask: {
            bool pendingNonempty = false;
            if (int32_t err = flag(Op::PendingTaskNonempty, pendingNonempty)) return err;
            if (pendingNonempty) {
                if (int32_t err = action(Op::PendingTaskEmpty)) return err;
                if (int32_t err = action(Op::PendingExitFalse)) return err;
                if (int32_t err = action(Op::PendingLimitZero)) return err;
                if (int32_t err = action(Op::SetForeground, {0.})) return err;
            } else {
                bool fg = false, paused = false;
                if (int32_t err = flag(Op::Foreground, fg)) return err;
                if (fg) {
                    if (int32_t err = flag(Op::Paused, paused)) return err;
                }
                if (fg && !paused) {
                    if (int32_t err = action(Op::SetCancelForeground, {1.})) return err;
                }
            }
            if (int32_t err = action(Op::ResultStatus, {0.})) return err;
            break;
        }
        case Command::Start:
            if (int32_t err = action(Op::StartRequest)) return err;
            if (int32_t err = action(Op::ResultStatus, {1.})) return err;
            break;
        case Command::TaskConfig:
        case Command::GlobalConfig: {
            bool isScript = false;
            if (int32_t err = flag(Op::TaskIsScript, isScript)) return err;
            if (isScript) {
                if (int32_t err = action(Op::ScriptConfigureTask)) return err;
                outEmit = false;
                return 0;
            }
            if (int32_t err = action(Op::SetProfile, {cmd == Command::TaskConfig ? 1. : 0.})) return err;
            if (int32_t err = action(Op::ResultCatalog)) return err;
            break;
        }
        case Command::ResetConfig: {
            bool isScript = false;
            if (int32_t err = flag(Op::GroupIsScript, isScript)) return err;
            if (isScript) {
                if (int32_t err = action(Op::ScriptResetGroup)) return err;
                outEmit = false;
                return 0;
            }
            if (int32_t err = action(Op::ResetProfile)) return err;
            if (int32_t err = action(Op::ResultCatalog)) return err;
            break;
        }
        case Command::Trigger: {
            bool isScript = false;
            if (int32_t err = flag(Op::TaskIsScript, isScript)) return err;
            if (isScript) {
                if (int32_t err = action(Op::ScriptToggleTask)) return err;
                outEmit = false;
                return 0;
            }
            bool reqEnabled = false;
            if (int32_t err = flag(Op::RequestEnabled, reqEnabled)) return err;
            if (reqEnabled) {
                bool avail = false;
                if (int32_t err = nativeAvailable(2., avail)) return err;
                if (!avail) return fail(8.);
            }
            bool previous = false;
            if (int32_t err = flag(Op::ProfileWasEnabled, previous)) return err;
            if (int32_t err = action(Op::SetTrigger)) return err;
            bool autoCombat = false;
            if (int32_t err = flag(Op::RequestAutoCombat, autoCombat)) return err;
            if (autoCombat && !previous) {
                bool reqEn2 = false;
                if (int32_t err = flag(Op::RequestEnabled, reqEn2)) return err;
                if (reqEn2) {
                    if (int32_t err = action(Op::IncrementCombatRevision)) return err;
                }
            }
            if (int32_t err = action(Op::ResultStatus, {0.})) return err;
            break;
        }
        case Command::TeamCode:
        case Command::TeamEditor:
        case Command::TeamExport:
        case Command::TeamCreate:
        case Command::TeamDelete:
        case Command::TeamSave:
        case Command::Team: {
            bool busy = false;
            if (int32_t err = flag(Op::TeamBusy, busy)) return err;
            if (busy) return fail(6.);
            if (cmd == Command::TeamCode) {
                if (int32_t err = action(Op::TeamCode)) return err;
            } else if (cmd == Command::TeamEditor) {
                if (int32_t err = action(Op::TeamEditor)) return err;
            } else if (cmd == Command::TeamExport) {
                if (int32_t err = action(Op::TeamExport)) return err;
            } else {
                if (int32_t err = teamEditGuard()) return err;
                if (cmd == Command::TeamCreate) {
                    if (int32_t err = action(Op::TeamCreate)) return err;
                } else if (cmd == Command::TeamDelete) {
                    if (int32_t err = action(Op::TeamDelete)) return err;
                } else if (cmd == Command::TeamSave) {
                    if (int32_t err = action(Op::TeamSave)) return err;
                } else {
                    return fail(9.);
                }
                if (int32_t err = action(Op::InvalidateParty)) return err;
                if (int32_t err = action(Op::ResultCatalog)) return err;
            }
            break;
        }
        case Command::Unknown:
            return fail(10.);
        }
        if (int32_t err = action(Op::ReplySuccess)) return err;
        outEmit = true;
        return 0;
    }

    int32_t command() const {
        bool shouldEmit = false;
        if (int32_t err = commandBody(shouldEmit); err != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return err;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::ReplyError)) return e;
        } else if (!shouldEmit) {
            return 0;
        }
        return action(Op::EmitReply);
    }

    int32_t triggerSettings(bool &outSettings) const {
        bool reqCfg = false;
        if (int32_t err = flag(Op::RequestConfigure, reqCfg)) return err;
        if (!reqCfg) {
            outSettings = false;
            return 0;
        }
        double countD = 0.;
        if (int32_t err = call(Op::ScriptsCount, countD)) return err;
        const size_t count = static_cast<size_t>(countD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::SelectScriptEntry, {double(index)})) return err;
            if (int32_t err = action(Op::LoadEntryFields)) return err;
            bool valMatch = false, trig = false;
            if (int32_t err = flag(Op::ScriptValueMatches, valMatch)) return err;
            if (valMatch) {
                if (int32_t err = flag(Op::ScriptTrigger, trig)) return err;
            }
            if (valMatch && trig) {
                double fieldsD = 0.;
                if (int32_t err = call(Op::ScriptFieldsCount, fieldsD)) return err;
                const size_t fields = static_cast<size_t>(fieldsD);
                for (size_t field = 0; field < fields; ++field) {
                    if (int32_t err = action(Op::SelectScriptField, {double(field)})) return err;
                    bool fMatch = false;
                    if (int32_t err = flag(Op::ScriptFieldMatches, fMatch)) return err;
                    if (fMatch) {
                        outSettings = true;
                        return 0;
                    }
                }
            }
        }
        outSettings = false;
        return 0;
    }

    int32_t scriptCommandBody() const {
        bool busy = false;
        if (int32_t err = flag(Op::ScriptsBusy, busy)) return err;
        if (busy) return action(Op::ScheduleScriptRetry);
        bool reqCfg = false;
        if (int32_t err = flag(Op::RequestConfigure, reqCfg)) return err;
        bool live = false;
        if (reqCfg) {
            double keyKind = 0.;
            if (int32_t err = call(Op::RequestKeyKind, keyKind)) return err;
            live = (keyKind == 0.);
        }
        bool settings = false;
        if (int32_t err = triggerSettings(settings)) return err;
        bool paused = false, finished = false, hasPending = false;
        if (int32_t err = flag(Op::Paused, paused)) return err;
        if (paused) {
            if (int32_t err = flag(Op::WorkerFinished, finished)) return err;
        }
        if (paused && finished) {
            if (int32_t err = flag(Op::HasPending, hasPending)) return err;
        }
        if ((!paused || !finished || hasPending) && !live && !settings) return fail(11.);
        if (reqCfg) return scriptConfigure();
        if (int32_t err = action(Op::SetScriptsBusy, {1.})) return err;
        if (int32_t err = action(Op::BuildScriptManageCommand)) return err;
        return action(Op::SpawnScriptManage);
    }

    int32_t scriptCommand() const {
        if (int32_t err = scriptCommandBody(); err != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return err;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::ReplyError)) return e;
            if (int32_t e = action(Op::EmitReply)) return e;
        }
        return 0;
    }

    int32_t scriptConfigure() const {
        bool stateExists = false;
        if (int32_t err = flag(Op::ScriptStateExists, stateExists)) return err;
        if (int32_t err = action(stateExists ? Op::ReadScriptState : Op::EmptyScriptState)) return err;
        if (int32_t err = action(Op::InitializeScriptChanges)) return err;
        bool found = false;
        double countD = 0.;
        if (int32_t err = call(Op::ChangedScriptCount, countD)) return err;
        const size_t count = static_cast<size_t>(countD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::SelectChangedScript, {double(index)})) return err;
            bool identMatches = false;
            if (int32_t err = flag(Op::ScriptIdentMatches, identMatches)) return err;
            if (!identMatches) continue;
            found = true;
            double key = 0.;
            if (int32_t err = call(Op::RequestKeyKind, key)) return err;
            if (key == 0. || key == 1.) {
                bool isBool = false;
                if (int32_t err = flag(Op::RequestValueBool, isBool)) return err;
                if (!isBool) return fail(12.);
                if (int32_t err = action(Op::SetScriptBoolean, {key})) return err;
                if (key == 0.) {
                    bool flagExists = false;
                    if (int32_t err = flag(Op::ScriptFlagExists, flagExists)) return err;
                    if (flagExists) {
                        if (int32_t err = action(Op::StoreScriptFlagValue)) return err;
                    }
                }
            } else if (key == 2.) {
                bool isNum = false;
                if (int32_t err = flag(Op::RequestValueNumber, isNum)) return err;
                if (!isNum) return fail(13.);
                double val = 0., integer = 0.;
                if (int32_t err = call(Op::RequestValueDouble, val)) return err;
                if (int32_t err = call(Op::RequestValueInt, integer)) return err;
                if (val != integer || integer < 1. || integer > 1'000'000.) return fail(13.);
                if (int32_t err = action(Op::SetScriptRepeat)) return err;
            } else {
                if (int32_t err = action(Op::LoadEntryFields)) return err;
                bool fieldFound = false;
                double fieldsD = 0.;
                if (int32_t err = call(Op::ScriptFieldsCount, fieldsD)) return err;
                const size_t fields = static_cast<size_t>(fieldsD);
                for (size_t field = 0; field < fields; ++field) {
                    if (int32_t err = action(Op::SelectScriptField, {double(field)})) return err;
                    bool fMatch = false;
                    if (int32_t err = flag(Op::ScriptFieldMatches, fMatch)) return err;
                    if (!fMatch) continue;
                    fieldFound = true;
                    if (int32_t err = action(Op::SetFieldValue)) return err;
                    if (int32_t err = action(Op::StoreField, {double(field)})) return err;
                }
                if (!fieldFound) return fail(14.);
                if (int32_t err = action(Op::StoreScriptValues)) return err;
            }
            if (int32_t err = action(Op::StoreChangedScript, {double(index)})) return err;
        }
        if (!found) return fail(15.);
        if (int32_t err = action(Op::StoreScriptSettings)) return err;
        if (int32_t err = action(Op::WriteScriptState)) return err;
        if (int32_t err = action(Op::CommitChangedScripts)) return err;
        if (int32_t err = action(Op::WriteScriptCatalog)) return err;
        if (int32_t err = action(Op::ResultCatalog)) return err;
        if (int32_t err = action(Op::EmitCatalogChanged)) return err;
        if (int32_t err = action(Op::ReplySuccess)) return err;
        return action(Op::EmitReply);
    }

    int32_t scriptReply() const {
        if (int32_t err = action(Op::DeleteWatcher)) return err;
        if (int32_t err = action(Op::SetScriptsBusy, {0.})) return err;
        bool respOk = false;
        if (int32_t err = flag(Op::ResponseOk, respOk)) return err;
        if (respOk) {
            if (int32_t err = action(Op::AdoptResponseScripts)) return err;
            if (int32_t err = action(Op::AdoptResponseTemplates)) return err;
            if (int32_t err = action(Op::ResultCatalog)) return err;
            if (int32_t err = action(Op::ResultSelectedScript)) return err;
            if (int32_t err = action(Op::ResultSnippet)) return err;
            if (int32_t err = action(Op::EmitCatalogChanged)) return err;
            if (int32_t err = action(Op::ReplySuccess)) return err;
            if (int32_t err = action(Op::EmitReply)) return err;
        } else {
            if (int32_t err = action(Op::ReplyResponseError)) return err;
        }
        bool loading = false;
        if (int32_t err = flag(Op::LoadingScripts, loading)) return err;
        if (loading) {
            if (int32_t err = action(Op::SetLoadingScripts, {0.})) return err;
            if (int32_t err = action(Op::EmitReady)) return err;
        }
        return 0;
    }

    int32_t scriptManage() const {
        if (int32_t err = action(Op::ScriptManage); err != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return err;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::ReplyError)) return e;
        }
        return 0;
    }

    int32_t initialize() const {
        const int32_t cacheErr = [&]() -> int32_t {
            if (int32_t e = action(Op::ReadInitialScripts)) return e;
            bool catExists = false;
            if (int32_t e = flag(Op::ScriptCatalogExists, catExists)) return e;
            if (catExists) return action(Op::ReadInitialTemplates);
            return 0;
        }();
        if (cacheErr != 0) {
            if (int32_t err = action(Op::ClearException)) return err;
        }
        if (int32_t err = action(Op::AppendBusinessTasks)) return err;
        if (int32_t err = action(Op::BindLaunchTimer, {50.})) return err;
        if (int32_t err = action(Op::DefaultModelPath)) return err;
        bool modelExists = false;
        if (int32_t err = flag(Op::ModelExists, modelExists)) return err;
        if (!modelExists) {
            if (int32_t err = action(Op::FallbackModelPath)) return err;
        }
        if (int32_t err = action(Op::CreateNotifications)) return err;
        return action(Op::BindExitTimer, {100.});
    }

    int32_t exitPoll() const {
        bool paused = false;
        if (int32_t err = flag(Op::Paused, paused)) return err;
        if (!paused) return action(Op::ExitTimerStop);
        bool idle = false;
        if (int32_t err = flag(Op::NotificationsIdle, idle)) return err;
        bool shouldQuit = idle;
        if (!shouldQuit) {
            double elapsed = 0.;
            if (int32_t err = call(Op::ExitElapsed, elapsed)) return err;
            shouldQuit = (elapsed > 180'000.);
        }
        if (shouldQuit) {
            if (int32_t err = action(Op::ExitTimerStop)) return err;
            if (int32_t err = action(Op::EmitQuit)) return err;
        }
        return 0;
    }

    int32_t invalidateParty() const {
        if (int32_t err = action(Op::SetTaskInCombat, {0.})) return err;
        if (int32_t err = action(Op::SetRetryingStep, {0.})) return err;
        if (int32_t err = action(Op::IncrementCombatRevision)) return err;
        return action(Op::EmitPartyInvalidated);
    }

    int32_t switchTeam() const {
        bool busy = false;
        if (int32_t err = flag(Op::TeamBusy, busy)) return err;
        if (busy) return fail(6.);
        if (int32_t err = teamEditGuard()) return err;
        if (int32_t err = action(Op::SnapshotTeams)) return err;
        if (int32_t err = action(Op::SetTeamBusy, {1.})) return err;
        return action(Op::SpawnTeamSwitch);
    }

    int32_t teamReply() const {
        if (int32_t err = action(Op::DeleteWatcher)) return err;
        if (int32_t err = action(Op::SetTeamBusy, {0.})) return err;
        if (int32_t err = action(Op::InvalidateParty)) return err;
        if (int32_t err = action(Op::ReplyRequestId)) return err;
        const int32_t bodyErr = [&]() -> int32_t {
            if (int32_t e = action(Op::ResultCatalog)) return e;
            if (int32_t e = action(Op::ResultTeamElapsed)) return e;
            if (int32_t e = action(Op::EmitCatalogChanged)) return e;
            return action(Op::ReplyData);
        }();
        if (bodyErr != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return bodyErr;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::ReplyError)) return e;
        }
        return action(Op::EmitReply);
    }

    int32_t teamWork() const {
        if (int32_t err = action(Op::StartTeamTimer)) return err;
        const int32_t bodyErr = [&]() -> int32_t {
            double cmdD = 0.;
            if (int32_t e = call(Op::RequestCommand, cmdD)) return e;
            const int32_t icmd = static_cast<int32_t>(cmdD);
            if (icmd < 0 || icmd > 20) return kInvalidAction;
            const Command cmd = static_cast<Command>(icmd);
            if (cmd == Command::TeamMode) {
                if (int32_t e = action(Op::SetTeamMode)) return e;
            } else if (cmd == Command::TeamAllMode) {
                if (int32_t e = action(Op::SetAllTeamModes)) return e;
            } else if (cmd == Command::TeamImport) {
                if (int32_t e = action(Op::TeamImport)) return e;
            } else {
                return fail(9.);
            }
            return action(Op::ReplyOk);
        }();
        if (bodyErr != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return bodyErr;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::ReplyError)) return e;
        }
        return action(Op::ReplyElapsed);
    }

    int32_t idle(bool &outIdle) const {
        bool paused = false, finished = false, teamBusy = false;
        if (int32_t err = flag(Op::Paused, paused)) return err;
        if (paused) {
            if (int32_t err = flag(Op::WorkerFinished, finished)) return err;
        }
        if (paused && finished) {
            if (int32_t err = flag(Op::TeamBusy, teamBusy)) return err;
        }
        outIdle = paused && finished && !teamBusy;
        return 0;
    }

    int32_t prepare() const {
        bool awake = false;
        if (int32_t err = flag(Op::AwakeActive, awake)) return err;
        if (!awake) {
            if (int32_t err = action(Op::LogAwakeFailure)) return err;
        }
        if (int32_t err = action(Op::SetWarming, {1.})) return err;
        if (int32_t err = action(Op::PostStatusSelected)) return err;
        if (int32_t err = action(Op::LogPreparation)) return err;
        bool reserve = false;
        if (int32_t err = flag(Op::EmergencyAvailable, reserve)) return err;
        if (int32_t err = action(Op::LogEmergency, {reserve ? 1. : 0.})) return err;
        if (int32_t err = action(Op::CreatePreparation)) return err;
        if (int32_t err = action(Op::Checkpoint)) return err;
        bool isScript = false;
        if (int32_t err = flag(Op::SelectedIsScript, isScript)) return err;
        if (!isScript) {
            if (int32_t err = action(Op::ValidateTeams)) return err;
        }
        if (int32_t err = action(Op::Checkpoint)) return err;
        for (;;) {
            bool ready = false;
            if (int32_t err = flag(Op::ModelsReady, ready)) return err;
            if (ready) break;
            if (int32_t err = action(Op::Wait, {0.02})) return err;
        }
        bool modelErrEmpty = false;
        if (int32_t err = flag(Op::ModelErrorEmpty, modelErrEmpty)) return err;
        if (!modelErrEmpty) {
            if (int32_t err = action(Op::ThrowModelError)) return err;
            return kHostError;
        }
        if (int32_t err = action(Op::Checkpoint)) return err;
        if (int32_t err = action(Op::LockLifecycle)) return err;
        const int32_t armErr = [&]() -> int32_t {
            if (int32_t e = action(Op::Checkpoint)) return e;
            return action(Op::BackendArm, {1.});
        }();
        const int32_t unlockErr = action(Op::UnlockLifecycle);
        if (armErr != 0) return armErr;
        if (unlockErr != 0) return unlockErr;
        if (int32_t err = action(Op::SetWarming, {0.})) return err;
        if (int32_t err = action(Op::LogPreparationDone)) return err;
        return action(Op::PostStatusSelected);
    }

    int32_t health() const {
        bool hb = false;
        if (int32_t err = flag(Op::Heartbeat, hb)) return err;
        if (!hb) {
            bool gate = false;
            if (int32_t err = flag(Op::GateActive, gate)) return err;
            if (!gate) {
                if (int32_t err = action(Op::ThrowCancelled)) return err;
                return kHostError;
            }
            if (int32_t err = action(Op::ReadDeviceState)) return err;
            bool devEmpty = false;
            if (int32_t err = flag(Op::DeviceErrorEmpty, devEmpty)) return err;
            double msg = 2.;
            if (devEmpty) {
                bool capConn = false, boxConn = false;
                if (int32_t err = flag(Op::CaptureConnected, capConn)) return err;
                if (capConn) {
                    if (int32_t err = flag(Op::BoxConnected, boxConn)) return err;
                }
                msg = (capConn && boxConn) ? 0. : 1.;
            }
            if (int32_t err = action(Op::ThrowInputFailure, {msg})) return err;
            return kHostError;
        }
        bool running = false;
        if (int32_t err = flag(Op::TaskRunning, running)) return err;
        if (running) {
            bool fg = false, cancelFg = false;
            if (int32_t err = flag(Op::Foreground, fg)) return err;
            if (fg) {
                if (int32_t err = flag(Op::CancelForeground, cancelFg)) return err;
            }
            if (fg && cancelFg) {
                if (int32_t err = action(Op::ThrowCancelled)) return err;
                return kHostError;
            }
            bool hasPoll = false;
            if (int32_t err = flag(Op::HasControlPoll, hasPoll)) return err;
            if (hasPoll) {
                if (int32_t err = action(Op::PollControls)) return err;
            }
        }
        double limit = 0.;
        if (int32_t err = call(Op::LimitSeconds, limit)) return err;
        if (limit > 0.) {
            double tNow = 0., began = 0.;
            if (int32_t err = now(tNow)) return err;
            if (int32_t err = call(Op::RunBegan, began)) return err;
            if (tNow - began >= limit) return fail(18.);
        }
        return 0;
    }

    int32_t progress() const {
        bool selected = false;
        if (int32_t err = flag(Op::SelectedEmpty, selected)) return err;
        if (int32_t err = action(Op::SelectProgressTask, {selected ? 1. : 0.})) return err;
        bool matches = false;
        if (int32_t err = flag(Op::ProgressTaskMatches, matches)) return err;
        if (!matches) {
            if (int32_t err = action(Op::ResetProgressTask)) return err;
        }
        if (int32_t err = action(Op::InitializeProgressPatch)) return err;
        double countD = 0.;
        if (int32_t err = call(Op::ProgressPatchCount, countD)) return err;
        const size_t count = static_cast<size_t>(countD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::MergeProgressEntry, {double(index)})) return err;
        }
        bool unchanged = false;
        if (int32_t err = flag(Op::ProgressUnchanged, unchanged)) return err;
        if (unchanged) return 0;
        if (int32_t err = action(Op::CommitProgress)) return err;

        bool hasCur = false;
        if (int32_t err = flag(Op::PatchContainsCurrent, hasCur)) return err;
        bool finalUpdate = false;
        if (hasCur) {
            double total = 0., current = 0.;
            if (int32_t err = call(Op::ProgressTotal, total)) return err;
            if (total > 0.) {
                if (int32_t err = call(Op::ProgressCurrent, current)) return err;
                finalUpdate = (current >= total);
            }
        }
        if (!finalUpdate) {
            bool hasFlow = false, stageUnchanged = false;
            if (int32_t err = flag(Op::PatchContainsFlow, hasFlow)) return err;
            if (!hasFlow) {
                if (int32_t err = flag(Op::ProgressStageUnchanged, stageUnchanged)) return err;
            }
            if (!hasFlow && stageUnchanged) {
                double tNow = 0., last = 0.;
                if (int32_t err = now(tNow)) return err;
                if (int32_t err = call(Op::LastProgress, last)) return err;
                if (tNow - last < 0.1) return 0;
            }
        }
        double tNow = 0.;
        if (int32_t err = now(tNow)) return err;
        if (int32_t err = action(Op::StoreProgressTime, {tNow})) return err;
        return action(Op::QueueProgress);
    }

    int32_t progressDelivery() const {
        bool gen = false, paused = false, gate = false;
        if (int32_t err = flag(Op::GenerationMatches, gen)) return err;
        if (gen) {
            if (int32_t err = flag(Op::Paused, paused)) return err;
        }
        if (gen && !paused) {
            if (int32_t err = flag(Op::GateActive, gate)) return err;
        }
        if (gen && !paused && gate) return action(Op::EmitProgress);
        return 0;
    }

    int32_t combatDelivery() const {
        bool gen = false, paused = false;
        if (int32_t err = flag(Op::GenerationMatches, gen)) return err;
        if (gen) {
            if (int32_t err = flag(Op::Paused, paused)) return err;
        }
        if (gen && !paused) return action(Op::EmitCombat);
        return 0;
    }

    int32_t infoProgress() const {
        if (int32_t err = action(Op::LogInfo)) return err;
        bool isStage = false;
        if (int32_t err = flag(Op::InfoIsStage, isStage)) return err;
        return action(isStage ? Op::PublishStageInfo : Op::PublishDetailInfo);
    }

    int32_t addTemplates() const {
        bool exist = false;
        if (int32_t err = flag(Op::UserTemplatesExist, exist)) return err;
        if (exist) return action(Op::AddUserTemplates);
        return 0;
    }

    int32_t dispatchBuiltin(double &outVal) const {
        bool avail = false;
        if (int32_t err = nativeAvailable(3., avail)) return err;
        if (!avail) return fail(19.);
        return call(Op::DispatchBuiltin, outVal);
    }

    int32_t registerScripts() const {
        double countD = 0.;
        if (int32_t err = call(Op::SnapshotScriptCount, countD)) return err;
        const size_t count = static_cast<size_t>(countD);
        for (size_t index = 0; index < count; ++index) {
            if (int32_t err = action(Op::SelectSnapshotScript, {double(index)})) return err;
            if (int32_t err = action(Op::StoreCustomScript)) return err;
            if (int32_t err = action(Op::LogScriptLoaded)) return err;
            bool trigger = false;
            if (int32_t err = flag(Op::ScriptTrigger, trigger)) return err;
            double intervalD = 0.;
            if (int32_t err = call(Op::ScriptInterval, intervalD)) return err;
            const double interval = (intervalD > 0.05) ? intervalD : 0.05;
            if (int32_t err = action(Op::AppendRunnableScript, {trigger ? 1. : 0., interval})) return err;
        }
        return 0;
    }

    int32_t recordResult() const {
        if (int32_t err = action(Op::WriteRunResult); err != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return err;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::LogResultFailure)) return e;
        }
        return 0;
    }

    int32_t stepDiagnosticBody() const {
        if (int32_t err = action(Op::BuildStepPaths)) return err;
        const int32_t capErr = [&]() -> int32_t {
            bool empty = false, mk = false, enc = false, open = false, wr = false, cm = false;
            if (int32_t e = flag(Op::StepFrameEmpty, empty)) return e;
            if (empty) return 0;
            if (int32_t e = flag(Op::CreateScreenshotDirectory, mk)) return e;
            if (!mk) return 0;
            if (int32_t e = flag(Op::EncodeStepImage, enc)) return e;
            if (!enc) return 0;
            if (int32_t e = flag(Op::OpenScreenshot, open)) return e;
            if (!open) return 0;
            if (int32_t e = flag(Op::WriteScreenshot, wr)) return e;
            if (!wr) return 0;
            if (int32_t e = flag(Op::CommitScreenshot, cm)) return e;
            if (!cm) return 0;
            return action(Op::SetScreenshotPath);
        }();
        const int32_t dispErr = action(Op::DisposeScreenshot);
        if (capErr != 0) return capErr;
        if (dispErr != 0) return dispErr;
        if (int32_t err = action(Op::SaveStepDiagnostic)) return err;
        double diagCount = 0.;
        if (int32_t err = call(Op::StepDiagnosticCount, diagCount)) return err;
        if (diagCount >= 3.) {
            if (int32_t err = action(Op::RemoveFirstStepDiagnostic)) return err;
        }
        if (int32_t err = action(Op::AppendStepDiagnostic)) return err;
        return action(Op::LogStepDiagnostic);
    }

    int32_t stepDiagnostic() const {
        if (int32_t err = stepDiagnosticBody(); err != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return err;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::LogStepFailure)) return e;
        }
        return 0;
    }

    int32_t errorScreenshot() const {
        bool lowMem = false;
        if (int32_t err = flag(Op::LowMemory, lowMem)) return err;
        if (lowMem) return 0;
        if (int32_t err = action(Op::ReadErrorFrame)) return err;
        bool avail = false;
        if (int32_t err = flag(Op::ErrorFrameAvailable, avail)) return err;
        if (!avail) return 0;
        if (int32_t err = action(Op::PrepareErrorImage)) return err;
        bool enc = false;
        if (int32_t err = flag(Op::EncodeErrorImage, enc)) return err;
        if (!enc) return 0;
        if (int32_t err = action(Op::BuildErrorScreenshot)) return err;
        bool open = false, wr = false, cm = false;
        if (int32_t err = flag(Op::OpenScreenshot, open)) return err;
        if (open) {
            if (int32_t err = flag(Op::WriteScreenshot, wr)) return err;
        }
        if (open && wr) {
            if (int32_t err = flag(Op::CommitScreenshot, cm)) return err;
        }
        if (open && wr && cm) {
            if (int32_t err = action(Op::LogScreenshot)) return err;
            if (int32_t err = action(Op::SetScreenshotPath)) return err;
        }
        if (int32_t err = action(Op::DisposeScreenshot)) return err;
        return action(Op::AppendNoticeImage);
    }

    int32_t disarm() const {
        if (int32_t err = action(Op::LockLifecycle)) return err;
        const int32_t bodyErr = [&]() -> int32_t {
            if (int32_t e = action(Op::StopGate)) return e;
            if (int32_t e = action(Op::SetPaused, {1.})) return e;
            if (int32_t e = action(Op::SetWarming, {0.})) return e;
            if (int32_t e = action(Op::BackendArm, {0.}); e != 0) {
                double kind = 0.;
                if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
                if (kind == 5.) return e;
                if (int32_t ce = action(Op::ClearException)) return ce;
                if (int32_t le = action(Op::LogException)) return le;
            }
            return 0;
        }();
        const int32_t unlockErr = action(Op::UnlockLifecycle);
        if (bodyErr != 0) return bodyErr;
        return unlockErr;
    }

    int32_t sessionLifetime() const {
        if (int32_t err = action(Op::ExecuteSession); err != 0) {
            double kind = 0.;
            if (int32_t ke = call(Op::ExceptionKind, kind)) return ke;
            if (kind == 5.) return err;
            if (int32_t e = action(Op::ClearException)) return e;
            if (int32_t e = action(Op::ReleaseEmergency)) return e;
            if (kind == 1.) {
                if (int32_t e = action(Op::SetCancelledFailure)) return e;
            } else {
                bool lowMem = false;
                if (int32_t e = flag(Op::ClassifyFailure, lowMem)) return e;
                if (int32_t e = action(Op::SetTaskFailure)) return e;
                if (lowMem) {
                    if (int32_t e = action(Op::LogLowMemoryError)) return e;
                }
                if (int32_t e = disarm()) return e;
                if (int32_t e = action(Op::BuildErrorEvent)) return e;
                bool isExecFail = false;
                if (int32_t e = flag(Op::IsExecutionFailure, isExecFail)) return e;
                if (int32_t e = action(isExecFail ? Op::SetErrorTraceback : Op::SetErrorType)) return e;
                if (int32_t e = action(Op::CreateErrorNotice)) return e;
                if (int32_t cerr = action(Op::CaptureErrorScreenshot); cerr != 0) {
                    double capKind = 0.;
                    if (int32_t ke = call(Op::ExceptionKind, capKind)) return ke;
                    if (capKind == 5.) return cerr;
                    if (int32_t e = action(Op::ClearException)) return e;
                    if (int32_t e = action(Op::LogScreenshotFailure)) return e;
                    if (int32_t e = action(Op::SetScreenshotError)) return e;
                }
                if (int32_t e = action(Op::SaveErrorDiagnostic)) return e;
                if (int32_t e = action(Op::AssignDiagnosticReport)) return e;
                if (int32_t e = action(Op::LogDiagnosticReport)) return e;
                if (int32_t e = action(Op::EmitErrorEvent)) return e;
                if (int32_t e = action(Op::NotifyError)) return e;
                if (int32_t e = action(Op::SetExitAfterFalse)) return e;
            }
        }
        if (int32_t err = disarm()) return err;
        if (int32_t err = action(Op::PostStatus)) return err;
        bool recorded = false;
        if (int32_t err = flag(Op::ResultRecorded, recorded)) return err;
        if (!recorded) {
            if (int32_t err = action(Op::RecordSelectedResult)) return err;
        }
        bool exitAfter = false;
        if (int32_t err = flag(Op::ExitAfter, exitAfter)) return err;
        if (exitAfter) {
            if (int32_t err = action(Op::QueueExit)) return err;
        }
        return action(Op::SetWorkerFinished, {1.});
    }

    int32_t scheduleExit() const {
        bool genMatch = false, hasPending = false;
        if (int32_t err = flag(Op::GenerationMatches, genMatch)) return err;
        if (!genMatch) return 0;
        if (int32_t err = flag(Op::HasPending, hasPending)) return err;
        if (hasPending) return 0;
        if (int32_t err = action(Op::LogWaitingExit)) return err;
        if (int32_t err = action(Op::StartExitWait)) return err;
        return action(Op::StartExitTimer);
    }

    int32_t run(int32_t methodId, double &outVal) const {
        if (methodId < 0 || methodId > 42) return kInvalidAction;
        switch (static_cast<Method>(methodId)) {
        case Method::Run: return runLoop();
        case Method::ResumeTriggers: return resumeTriggers();
        case Method::CancelTask: return cancelTask();
        case Method::ScriptIterations: {
            bool h = false;
            const int32_t err = scriptIterations(h);
            if (err == 0) outVal = h ? 1. : 0.;
            return err;
        }
        case Method::Pause: return pause();
        case Method::Start: return start();
        case Method::TryLaunch: return tryLaunch();
        case Method::Destroy: return destroy();
        case Method::Notify: return notify();
        case Method::PostStatus: return postStatus();
        case Method::Load: return load();
        case Method::BeginPreload: return beginPreload();
        case Method::LoadModels: return loadModels();
        case Method::Catalog: return catalog();
        case Method::Status: return status();
        case Method::Command: return command();
        case Method::ScriptCommand: return scriptCommand();
        case Method::ScriptConfigure: return scriptConfigure();
        case Method::ScriptReply: return scriptReply();
        case Method::ScriptManage: return scriptManage();
        case Method::Initialize: return initialize();
        case Method::ExitPoll: return exitPoll();
        case Method::InvalidateParty: return invalidateParty();
        case Method::SwitchTeam: return switchTeam();
        case Method::TeamReply: return teamReply();
        case Method::TeamWork: return teamWork();
        case Method::Idle: {
            bool isIdle = false;
            const int32_t err = idle(isIdle);
            if (err == 0) outVal = isIdle ? 1. : 0.;
            return err;
        }
        case Method::Prepare: return prepare();
        case Method::Health: return health();
        case Method::Progress: return progress();
        case Method::ProgressDelivery: return progressDelivery();
        case Method::CombatDelivery: return combatDelivery();
        case Method::InfoProgress: return infoProgress();
        case Method::AddTemplates: return addTemplates();
        case Method::BuiltinDispatch: return dispatchBuiltin(outVal);
        case Method::RegisterScripts: return registerScripts();
        case Method::RequireFrame: {
            bool avail = false;
            if (int32_t err = flag(Op::FrameAvailable, avail)) return err;
            if (!avail) return fail(20.);
            return 0;
        }
        case Method::RecordResult: return recordResult();
        case Method::StepDiagnostic: return stepDiagnostic();
        case Method::ErrorScreenshot: return errorScreenshot();
        case Method::SessionLifetime: return sessionLifetime();
        case Method::Disarm: return disarm();
        case Method::ScheduleExit: return scheduleExit();
        }
        return kInvalidAction;
    }

private:
    const okww::rust::EngineHost &host_;
};

} // namespace

extern "C" int32_t okww_rs_engine_run(
    const okww::rust::EngineHost *host,
    int32_t method,
    const double * /*args*/,
    size_t arg_count,
    double *out3) {
    if (!host || !host->invoke || !out3) return kInvalidAction;
    if (arg_count != 0) return kInvalidAction;
    double result = 0.;
    const int32_t status = EngineRunner(*host).run(method, result);
    if (status != 0) return status;
    out3[0] = result;
    return 1;
}

extern "C" int32_t okww_rs_engine_command_kind(const uint8_t *bytes, size_t len) {
    const std::string_view sv =
        (bytes && len > 0) ? std::string_view(reinterpret_cast<const char *>(bytes), len)
                           : std::string_view();
    return static_cast<int32_t>(parseCommand(sv));
}

extern "C" int32_t okww_rs_engine_script_key(const uint8_t *bytes, size_t len) {
    const std::string_view sv =
        (bytes && len > 0) ? std::string_view(reinterpret_cast<const char *>(bytes), len)
                           : std::string_view();
    if (sv == "_enabled") return 0;
    if (sv == "_continuous") return 1;
    if (sv == "_repeat") return 2;
    return 3;
}
