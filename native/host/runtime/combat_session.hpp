#pragma once
#include "combat_vision.hpp"
#include "axis_recorder.hpp"
#include "session_abi.hpp"
#include "team_store.hpp"
#include "raid_roster.hpp"
namespace okww::runtime {
class CharacterDead final : public CombatEnded {
  public:
    CharacterDead() : CombatEnded("复苏弹窗中断战斗，本轮尚未完成") {}
};
class CharacterRevived final : public CombatEnded {
  public:
    CharacterRevived() : CombatEnded("死亡后已免费恢复，需要重新进入并执行本轮") {}
};
struct CombatOptions {
    double waitSeconds = 200;
    bool required = true, target = false, realmEntryAtHealPoint = false, useLiberation = true;
    double maximumSeconds = 1800;
    bool confirmedSettlementHandoff = false;
    // A task may restore its own boss location after free healing. It must
    // throw on failure; returning still reports CharacterRevived, never a win.
    std::function<void()> recover;
};
// The GUI task registry remains gated until character/team and recovery parity
// is complete. This connects native rotations to real native vision and HID.
class CombatSession final : public CombatHost {
    TaskContext &context_;
    CombatVision vision_;
    std::vector<std::unique_ptr<Character>> party_;
    std::shared_ptr<TeamStore> teams_;
    QString selectedTeam_;
    std::unique_ptr<TeamMacro> macro_;
    QVector<CharacterDefinition> partyDefinitions_;
    Concerto concerto_;
    QString calibrationPath_;
    bool engaged_ = false, checking_ = false, checkingDialog_ = false, canBreak_ = false;
    bool healthCache_ = false, openWorld_ = false;
    bool combatScope_ = false;
    // Rust-owned combat state machine fields (exposed via session_state.def).
    // 0 = OUT, 1 = UNCERTAIN, 2 = IN.
    int combatState_ = 0;
    double lastEvidenceAt_ = 0, uncertainSince_ = 0, lastEvidenceSeq_ = -1;
    double lastCaptureSession_ = 0;
    double combatDeadline_ = 0;
    // Evidence provenance shared with the Rust state machine.
    uint64_t captureSessionId_ = 0;
    uint64_t lastObservedFrameVersion_ = 0;
    uint8_t combatOutConfirmed_ = 0;
    bool physicalFWasDown_ = false, pendingMacroReset_ = false;
    uint64_t enabledRevision_ = 0;
    int combatCount_ = 0;
    int supportHandoffTarget_ = -1;
    int targetEscCount_ = 0;
    bool lockConfirmed_ = false;
    int lockStableCount_ = 0;
    int unlockStableCount_ = 0;
    double lastLockAttemptAt_ = -1;
    double lastLockAttemptSeq_ = -1;
    double lockWindowStartAt_ = -1;
    double fGraceUntil_ = -1;
    bool forcedEndgameBattle_ = false;
    double healthLostSince_ = -1;
    uint64_t checkedVersion_ = UINT64_MAX;
    double lastInterval_ = 0, lastDeathCheck_ = 0, lastBreakCheck_ = 0, lastHealthCheck_ = -1;
    double lastWorkshopObservation_ = -1;
    double lastHealthSeen_ = -1;
    uint64_t partyScanVersion_ = UINT64_MAX;
    QJsonObject bridgeInfo_, lastPartyReport_;
    QByteArray lastPartyKey_;
    double lastPartyReportAt_ = -1;
    std::array<QList<double>, 2> switchFrameInput_, switchConfirm_;
    std::array<i64, 2> switchSentAt_{};
    uint64_t workshopSwitchMarked_ = 0;
    int downedCandidateIndex_ = -1;
    int downedCount_ = 0;
    double downedSince_ = -1;
    uint64_t downedFrameSeq_ = 0;
    bool confirmingDowned_ = false;
    std::array<double, 3> downedAliveCooldownUntil_{{-1, -1, -1}};
    std::optional<bool> roundChallengeResult_;
    bool confirmDownedTeammateWithoutPopup();
    raid::Roster raidRoster_;
    bool raidRosterActive_ = false;
    int raidLastTarget_ = -1, raidLastActor_ = -1;
    double raidLastInputAt_ = -1.;
    bool raidSlotUnavailable(int slot);
    void raidNoteSwitch(int slot);
    bool raidDeathDialog();
    AxisRunRecorder axis_;
    bool axisScope_ = false, axisStarted_ = false;
    QHash<int, QString> axisSkills_;
    bool traceCombat(const std::function<bool()> &run);
    void beginAxis() noexcept;
    void reportAxisRead(const rust::BattleObservation &sample, uint32_t request) noexcept;
    void recordSwitchInput(size_t mode);
    void recordSwitchConfirmation(size_t mode);
    void publishParty(const QString &codeState = "ready");
    bool interval(double seconds);
    void watchdog();
    bool healthBar();
    bool echoFinishAssist() const { return context_.task == "FarmEchoTask" || context_.task == "FarmEchoTask2"; }
    bool targetEnemy();
    bool checkBreak() override;
    void updatePortraits();
    void switchHealer();
    Character *current();
    bool combatActive();
    void resetCombat();
    void performCurrent();
    void rustRecover(rust::SessionMethod, bool realmEntryAtHealPoint,
                     const std::function<void()> &custom = {});
    bool rustAccess(rust::SessionOp, const double *, double *, uint64_t &revision, Character *&actor,
                    const std::exception_ptr &error);
    rust::BattleObservation observeBattle(uint32_t request, const FreezeTimeline *timeline = nullptr);
    template <class Action>
    double rustRun(rust::SessionMethod method, std::span<const double> args, Action &&action) {
        uint64_t revision = 0;
        Character *actor = nullptr;
        return rust::sessionRun(
            method, args,
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &error) {
                if (!rustAccess(op, a, out, revision, actor, error))
                    action(op, a, out, error);
            }, [this](uint32_t request) { return observeBattle(request); });
    }
    double rustRun(rust::SessionMethod method, std::span<const double> args = {}) {
        return rustRun(method, args,
                       [](rust::SessionOp, const double *, double *, const std::exception_ptr &) {
                           fail("Rust 战斗宿主操作无效");
                       });
    }

  public:
    CombatSession(TaskContext &context, const QString &resources, const QString &profileDirectory,
                  std::shared_ptr<TeamStore> teams = {});
    bool loadParty();
    void pollControls();
    bool runAutoCombat();
    bool active();
    bool combatOnce(const CombatOptions &options = {});
    void armFGrace(double graceSeconds) {
        fGraceUntil_ = graceSeconds > 0. ? now() + graceSeconds : -1.;
        macroRearmAt = now();
        pendingMacroReset_ = true;
        if (axis_.active())
            axis_.recordEvent("f_grace_start", now(), {{"grace", graceSeconds}});
    }
    void clearFGrace() { fGraceUntil_ = -1.; }
    void setForcedEndgameBattle(bool enabled) { forcedEndgameBattle_ = enabled; }
    void setRaidRosterActive(bool enabled) {
        raidRosterActive_=enabled;
        raidRoster_={};
        raidLastTarget_=raidLastActor_=-1;
        raidLastInputAt_=-1.;
    }
    void recoverStartingPopup(bool realmEntryAtHealPoint = false);
    std::function<bool()> onCombatCheck, combatEndCondition;
    // Optional dungeon UI handoff. Only the owning stage may supply new,
    // explicit settlement evidence while the combat HUD is hidden.
    std::function<bool()> raidSettlementDuringHudWait;
    double targetEnemyTimeout = 0.9;
    bool hasHealthBar() { return healthBar(); }
    bool hasEchoBossHealth() { return healthBar() || vision_.lowBossHealth() || vision_.shieldedBossHealth(); }
    std::optional<bool> challengeResult() { return vision_.challengeResult(); }
    std::optional<bool> observedRoundChallengeResult() const { return roundChallengeResult_; }
    bool closeRevivalDialog();
    double now() const override { return context_.execution.now(); }
    void sleep(double seconds) override;
    void nextFrame() override;
    int partyCount() override { return vision_.party().size; }
    void refreshObservation() override;
    void preciseWait(double seconds) override { context_.execution.wait(seconds); }
    void workshopCheckpoint() override;
    QJsonObject workshopTaskConfig() const override;
    QJsonObject workshopVisionObservation(const QString &group, const QJsonArray &animationFreezes) override;
    QJsonObject workshopVisionConfig() const override {
        return {{"shared_combat_vision", true}, {"shared_battle_observation", true}, {"shared_switch_confirmation", true},
                {"cloud", context_.cloudGame()}, {"streamed", context_.streamedImage()},
                {"desktop", context_.streamedCapture},
                {"capture_card", !context_.streamedCapture && !context_.browserCapture},
                {"local_game", context_.localDesktopGame},
                {"grace", context_.profile.value("Cloud Game", "Health Lost Grace", 3.)},
                {"retarget_interval", context_.profile.value("Cloud Game", "Retarget Interval", .8)}};
    }
    bool combatEngaged() const override { return engaged_; }
    int combatState() const override { return combatState_; }
    void rawTap(const QString &key, double hold) override { context_.input.key(key, hold); }
    void rawClick(const QString &button, double hold) override { context_.input.click({}, hold, button); }
    cv::Mat namedImage(const QString &name) override;
    void clickRelative(double x, double y) override {
        context_.input.click(gamePoint({context_.frame.cols, context_.frame.rows}, x, y), .2);
    }
    void scroll(int steps) override {
        context_.input.scroll(steps, QPointF(context_.frame.cols * .5, context_.frame.rows * .5));
    }
    void snapshot(const QString &name) override;
    QString dodgeKey() const override { return context_.hotkey("Dodge Key", "shift"); }
    void clearBreak() override { canBreak_ = false; }
    bool macroBreakPrompt() override;
    bool visibleBreakPrompt(double threshold = .8) override;
    uint64_t observationId() const override { return context_.frameVersion; }
    double concertoAreaRatio(Character &character) override;
    cv::Mat frameImage() override { return context_.frame; }
    QJsonObject workshopCommand(QJsonObject command) override;
    void workshopTelemetry(QJsonObject info) override {
        bridgeInfo_ = std::move(info);
        publishParty();
    }
    bool visibleTarget() override;
    void checkCombat() override;
    bool inTeam() override { return vision_.party().visible; }
    bool openWorldAutoCombat() const override { return openWorld_; }
    bool hasCd(Skill skill, int index = -1) override;
    double cooldown(Skill skill, int index = -1) override;
    bool available(Skill skill, int index = -1, bool checkColor = true, bool checkCd = true) override;
    double highlighted(Skill skill) override;
    double white(const QString &box) override { return vision_.white(box); }
    double levitatorWhite() override { return vision_.white("edge_levitator"); }
    bool forte(Forte kind) override { return vision_.forte(kind); }
    double concerto(Character &character) override;
    void tap(QString key, double after = 0, double between = -1, double down = .01) override;
    QString hotkey(Skill skill) const override;
    QString toolKey() const override { return context_.hotkey("Tool Key", "t"); }
    QString jumpKey() const override { return context_.hotkey("Jump Key", "space"); }
    void click(QString button = "left", double between = -1) override;
    void mouseDown(QString button = "left") override { context_.input.buttonDown(button); }
    void mouseUp(QString button = "left") override { context_.input.buttonUp(button); }
    void keyDown(QString key) override { context_.input.keyDown(key); }
    void keyUp(QString key) override { context_.input.keyUp(key); }
    void switchNext(Character &current, bool freeIntro = false, bool targetLowCon = false,
                    const SwitchAction &post = {}) override;
    QVector<Character *> characters() override;
    bool breakF(bool force = false) override;
    bool feature(const QString &name, double threshold = .8, const QString &box = {}) override;
    QString bestInBox(const QString &box, const QStringList &names, double threshold = .6) override;
    double whiteRatio(QSize reference, QRect area, cv::Scalar lower = {250, 246, 244},
                      bool hc = true) override;
    QJsonValue characterSetting(const QString &name, QJsonValue fallback = {}) override {
        return context_.profile.value("Character Config", name, fallback);
    }
    QString targetName() const override;
    int partyIndex() override { return vision_.party().current; }
    QString taskId() const override { return context_.task; }
    cv::Mat imageRegion(QSize reference, QRect area, bool hc = true) override;
    bool partialFeature(const QString &name, double top, double boxHeight, double threshold) override {
        return bool(
            context_.find(name, {.threshold = threshold, .templateTop = top, .searchHeight = boxHeight}));
    }
    bool featureInRegion(const QString &name, QSize reference, QRect area, double threshold) override;
    bool targetLocked() override;
    void ensureElement(Character &character) override;
    int segmentedGauge(QSize reference, QRect area, ColorRange color, int segments, int minFrequency,
                       int maxFrequency, double minAmplitude) override;
    bool isAutoCombatTask() const override { return context_.task == "AutoCombatTask"; }
    bool remoteDesktopCombat() const override {
        return context_.streamedCapture && !context_.localDesktopGame && context_.streamedImage();
    }
    void log(const QString &message) override;
};
} // namespace okww::runtime
