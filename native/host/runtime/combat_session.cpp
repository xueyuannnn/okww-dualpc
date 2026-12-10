#include "combat_session.hpp"
#include "common.hpp"
#include "diagnostics.hpp"
#include "interaction.hpp"
#include "workshop.hpp"
#include <opencv2/imgcodecs.hpp>
namespace okww::runtime {
namespace {

QString skillName(Skill skill) {
    return QStringList{"resonance", "echo", "liberation", "extra_action"}[int(skill)];
}
QString skillMonitorName(Skill skill) {
    return QStringList{"共鸣技能 · E", "声骸技能 · Q", "共鸣解放 · R", "额外动作"}[int(skill)];
}
} // namespace
CombatSession::CombatSession(TaskContext &context, const QString &resources, const QString &directory,
                             std::shared_ptr<TeamStore> teams)
    : context_(context), vision_(context, resources + "/native/resources/characters.json"),
      teams_(std::move(teams)), calibrationPath_(directory + "/_con_full_size.json") {
    std::array<double, 6> areas{};
    QJsonObject saved;
    rustRun(rust::SessionMethod::Initialize, {},
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::CalibrationExists:
                    out[0] = QFile::exists(calibrationPath_);
                    break;
                case rust::SessionOp::ReadCalibration:
                    saved = readJson(calibrationPath_);
                    break;
                case rust::SessionOp::CalibrationValue:
                    areas[size_t(a[0])] = saved[QString::number(int(a[0]))].toDouble();
                    break;
                case rust::SessionOp::CreateConcerto:
                    concerto_ = Concerto(areas);
                    break;
                case rust::SessionOp::InitialRevision:
                    enabledRevision_ = context_.state->combatEnableRevision;
                    break;
                default:
                    fail("Rust 战斗初始化宿主操作无效");
                }
            });
}
QJsonObject CombatSession::workshopTaskConfig() const {
    QJsonObject result;
    rust::sessionRun(rust::SessionMethod::WorkshopTaskConfig, {},
                     [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                         switch (op) {
                         case rust::SessionOp::ReadTaskConfig: {
                             result = context_.profile.group(context_.task);
                             break;
                         }
                         case rust::SessionOp::OverrideCount: {
                             out[0] = double(context_.taskOverrides.size());
                             break;
                         }
                         case rust::SessionOp::MergeOverride: {
                             const auto it = std::next(context_.taskOverrides.constBegin(), int(a[0]));
                             result[it.key()] = it.value();
                             break;
                         }
                         default:
                             fail("Rust WorkshopTaskConfig 宿主操作无效");
                         }
                     });
    return result;
}
QString CombatSession::targetName() const {
    const std::array args{double(context_.frame.cols)};
    const auto slot = rust::sessionRun(rust::SessionMethod::TargetName, args,
                                       [](rust::SessionOp, const double *, double *,
                                          const std::exception_ptr &) { fail("Rust 目标模板操作无效"); });
    const QString names[]{"has_target", "has_target_169"};
    return names[int(slot)];
}
void CombatSession::ensureElement(Character &character) {
    rustRun(rust::SessionMethod::EnsureElement, {},
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::CharacterRing: {
                    out[0] = character.state.ringIndex;
                    break;
                }
                case rust::SessionOp::CallCharacterConcerto: {
                    out[0] = concerto(character);
                    break;
                }
                default:
                    fail("Rust EnsureElement 宿主操作无效");
                }
            });
}
void CombatSession::log(const QString &message) {
    rustRun(rust::SessionMethod::LogIfInfo, {},
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::EmitCombatLog: {
                    context_.info("战斗", message);
                    break;
                }
                default:
                    fail("Rust LogIfInfo 宿主操作无效");
                }
            });
}
void CombatSession::pollControls() { rustRun(rust::SessionMethod::PollControls); }
Character *CombatSession::current() {
    const auto index = rustRun(rust::SessionMethod::Current);
    return index < 0 ? nullptr : party_.at(size_t(index)).get();
}
cv::Mat CombatSession::namedImage(const QString &name) {
    const auto box = vision_.box(name).intersected({0, 0, context_.frame.cols, context_.frame.rows});
    cv::Mat result;
    rustRun(rust::SessionMethod::NamedImage, {},
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::NamedRegionEmpty: {
                    out[0] = box.isEmpty();
                    break;
                }
                case rust::SessionOp::CloneNamedImage: {
                    result = context_.frame(cv::Rect(box.x(), box.y(), box.width(), box.height())).clone();
                    break;
                }
                default:
                    fail("Rust NamedImage 宿主操作无效");
                }
            });
    return result;
}
void CombatSession::snapshot(const QString &name) {
    QString path, safe;
    std::vector<uchar> bytes;
    std::optional<QSaveFile> file;
    rustRun(rust::SessionMethod::Snapshot, {},
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::SnapshotPath: {
                    path = QFileInfo(calibrationPath_).absolutePath() + "/../logs";
                    break;
                }
                case rust::SessionOp::MakeSnapshotDirectory: {
                    out[0] = QDir().mkpath(path);
                    break;
                }
                case rust::SessionOp::SanitizeSnapshotName: {
                    safe = name;
                    safe.remove(QRegularExpression("[<>:\"/\\\\|?*]"));
                    break;
                }
                case rust::SessionOp::EncodeSnapshot: {
                    out[0] = cv::imencode(".png", context_.frame, bytes);
                    break;
                }
                case rust::SessionOp::CreateSnapshotFile: {
                    file.emplace(path + "/" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz_") +
                                 safe.left(80) + ".png");
                    break;
                }
                case rust::SessionOp::OpenSnapshot: {
                    out[0] = file->open(QIODevice::WriteOnly);
                    break;
                }
                case rust::SessionOp::WriteSnapshot: {
                    out[0] = file->write(reinterpret_cast<const char *>(bytes.data()), bytes.size()) ==
                             static_cast<qint64>(bytes.size());
                    break;
                }
                case rust::SessionOp::CommitSnapshot: {
                    out[0] = file->commit();
                    break;
                }
                default:
                    fail("Rust Snapshot 宿主操作无效");
                }
            });
}
QVector<Character *> CombatSession::characters() {
    QVector<Character *> result;
    rustRun(rust::SessionMethod::Characters, {},
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::AppendMemberPointer: {
                    result.append(party_.at(size_t(a[0])).get());
                    break;
                }
                default:
                    fail("Rust Characters 宿主操作无效");
                }
            });
    return result;
}
void CombatSession::publishParty(const QString &codeState) {
    QJsonArray members;
    QJsonObject identity, report;
    QByteArray key;
    rustRun(rust::SessionMethod::PublishParty, {},
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::HasCombatInfo: {
                    out[0] = bool(context_.combatInfo);
                    break;
                }
                case rust::SessionOp::AppendPartyMember: {
                    const auto &member = *party_.at(size_t(a[0]));
                    members.append(QJsonObject{{"class", member.state.className},
                                               {"name", member.state.name},
                                               {"index", member.state.index},
                                               {"current", a[1] != 0}});
                    break;
                }
                case rust::SessionOp::SelectedTeamEmpty: {
                    out[0] = selectedTeam_.isEmpty();
                    break;
                }
                case rust::SessionOp::BuildPartyIdentity: {
                    const char *modes[]{"builtin", "python", "native-team"};
                    identity = {{"members", members},
                                {"mode", QLatin1String(modes[int(a[0])])},
                                {"code_state", codeState},
                                {"verified", a[1] != 0}};
                    break;
                }
                case rust::SessionOp::BuildPartyKey: {
                    key = QJsonDocument(identity).toJson(QJsonDocument::Compact);
                    break;
                }
                case rust::SessionOp::InitializePartyReport: {
                    report = identity;
                    if (context_.streamedCapture || context_.streamedImage()) report["hud"] = context_.partyObservation;
                    if (context_.streamedCapture) report["recognition"] = QJsonObject{
                        {"mode",context_.localDesktopGame ? "local" : "remote"},
                        {"configured",context_.desktopRecognitionMode},
                        {"compressed_tolerance",context_.streamedImage()},
                        {"environment",context_.recognitionEnvironment}};
                    if (context_.cardFrameFormat)
                        report["recognition"] = QJsonObject{{"mode", "card"},
                            {"capture_format", formatName(*context_.cardFrameFormat)},
                            {"color_profile", context_.rgb24CardImage() ? "rgb24" : "nv12"}};
                    QJsonObject timing;
                    const auto p95 = [](QList<double> samples) -> QJsonValue {
                        if (samples.isEmpty()) return {};
                        std::sort(samples.begin(), samples.end());
                        return samples[qsizetype(std::ceil(samples.size() * .95)) - 1];
                    };
                    for (size_t i = 0; i < switchConfirm_.size(); ++i)
                        if (!switchFrameInput_[i].isEmpty() || !switchConfirm_[i].isEmpty())
                            timing[i ? "python" : "builtin"] = QJsonObject{
                                {"capture_to_switch_input_p95_ms", p95(switchFrameInput_[i])},
                                {"capture_to_switch_input_samples", switchFrameInput_[i].size()},
                                {"input_to_confirmed_switch_p95_ms", p95(switchConfirm_[i])},
                                {"input_to_confirmed_switch_samples", switchConfirm_[i].size()}};
                    if (!timing.isEmpty()) report["switch_timing"] = timing;
                    report["target_observation"] = vision_.targetEvidence();
                    break;
                }
                case rust::SessionOp::AppendPartyBridge: {
                    report["bridge"] = bridgeInfo_;
                    break;
                }
                case rust::SessionOp::PartyReportMatches: {
                    out[0] = report == lastPartyReport_;
                    break;
                }
                case rust::SessionOp::PartyKeyMatches: {
                    out[0] = key == lastPartyKey_;
                    break;
                }
                case rust::SessionOp::StorePartyKey: {
                    lastPartyKey_ = key;
                    break;
                }
                case rust::SessionOp::StorePartyReport: {
                    lastPartyReport_ = report;
                    break;
                }
                case rust::SessionOp::EmitPartyInfo: {
                    context_.combatInfo(std::move(report));
                    break;
                }
                default:
                    fail("Rust PublishParty 宿主操作无效");
                }
            });
}
bool CombatSession::loadParty() {
    QVector<std::optional<CharacterIdentity>> identities;
    std::optional<CharacterIdentity> observed;
    CharacterDefinition definition;
    QString selected;
    return rustRun(rust::SessionMethod::LoadParty, {},
                   [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                       switch (op) {
                       case rust::SessionOp::PartyScanMatches: {
                           out[0] = partyScanVersion_ == context_.frameVersion;
                           break;
                       }
                       case rust::SessionOp::StorePartyScan: {
                           partyScanVersion_ = context_.frameVersion;
                           break;
                       }
                       case rust::SessionOp::ReadIdentity: {
                           observed = vision_.character(int(a[0]), a[1] != 0 ? &party_.at(size_t(a[0]))->state
                                                                             : nullptr);
                           break;
                       }
                       case rust::SessionOp::ObservedIdentityExists: {
                           out[0] = observed.has_value();
                           break;
                       }
                       case rust::SessionOp::ObservedIdentitySupported: {
                           out[0] = nativeCharacterClasses().contains(observed->definition.className);
                           break;
                       }
                       case rust::SessionOp::UnsupportedCharacter: {
                           fail("当前队伍的 " + observed->definition.className +
                                " 暂不支持；未发送战斗输入。");
                           break;
                       }
                       case rust::SessionOp::AppendIdentity: {
                           identities.append(observed);
                           break;
                       }
                       case rust::SessionOp::IdentityExists: {
                           out[0] = identities.at(int(a[0])).has_value();
                           break;
                       }
                       case rust::SessionOp::IdentityCount: {
                           out[0] = double(identities.size());
                           break;
                       }
                       case rust::SessionOp::MemberExists: {
                           out[0] = bool(party_.at(size_t(a[0])));
                           break;
                       }
                       case rust::SessionOp::MemberMatchesIdentity: {
                           out[0] = party_.at(size_t(a[0]))->state.name ==
                                    identities.at(int(a[0]))->definition.canonical;
                           break;
                       }
                       case rust::SessionOp::DropMacro: {
                           macro_.reset();
                           break;
                       }
                       case rust::SessionOp::ClearSelectedTeam: {
                           selectedTeam_.clear();
                           break;
                       }
                       case rust::SessionOp::ResizeParty: {
                           party_.resize(size_t(a[0]));
                           break;
                       }
                       case rust::SessionOp::ResizeDefinitions: {
                           partyDefinitions_.resize(int(a[0]));
                           break;
                       }
                       case rust::SessionOp::CopyIdentityDefinition: {
                           definition = identities.at(int(a[0]))->definition;
                           break;
                       }
                       case rust::SessionOp::CreateIdentifiedMember: {
                           CharacterState state;
                           state.index = int(a[0]);
                           state.name = definition.canonical;
                           state.role = definition.role;
                           state.buffTime = definition.buffTime;
                           state.ringIndex = definition.element;
                           state.confidence = identities.at(int(a[0]))->confidence;
                           party_.at(size_t(a[0])) = makeCharacter(definition.className, *this, state);
                           break;
                       }
                       case rust::SessionOp::StoreIdentityDefinition: {
                           partyDefinitions_[int(a[0])] = definition;
                           break;
                       }
                       case rust::SessionOp::CreateUnknownMember: {
                           CharacterState state;
                           state.index = int(a[0]);
                           state.name = "unknown";
                           party_.at(size_t(a[0])) = makeCharacter("BaseChar", *this, state);
                           break;
                       }
                       case rust::SessionOp::TeamsExist: {
                           out[0] = bool(teams_);
                           break;
                       }
                       case rust::SessionOp::ReadTeamSelection: {
                           selected = teams_->selection(*this);
                           break;
                       }
                       case rust::SessionOp::EmptyTeamSelection: {
                           selected = {};
                           break;
                       }
                       case rust::SessionOp::TeamSelectionMatches: {
                           out[0] = selected == selectedTeam_;
                           break;
                       }
                       case rust::SessionOp::StoreTeamSelection: {
                           selectedTeam_ = selected;
                           break;
                       }
                       case rust::SessionOp::ClearBridgeInfo: {
                           bridgeInfo_ = {};
                           break;
                       }
                       case rust::SessionOp::SelectionPython: {
                           out[0] = selected.startsWith("python:");
                           break;
                       }
                       case rust::SessionOp::PublishPartyState: {
                           publishParty(a[0] != 0 ? "loading" : "ready");
                           break;
                       }
                       case rust::SessionOp::CreateSelectedMacro: {
                           macro_ = teams_->create(selected, *this);
                           break;
                       }
                       default:
                           fail("Rust LoadParty 宿主操作无效");
                       }
                   }) != 0;
}
bool CombatSession::interval(double seconds) {
    const std::array args{seconds};
    return rustRun(rust::SessionMethod::Interval, args) != 0;
}
void CombatSession::tap(QString key, double after, double between, double down) {
    const std::array args{after, between, down};
    rustRun(rust::SessionMethod::Tap, args,
            [&](rust::SessionOp op, const double *a, double *, const std::exception_ptr &) {
                if (op == rust::SessionOp::InputKey)
                    context_.input.key(key, a[0]);
                else
                    fail("Rust 战斗按键宿主操作无效");
            });
}
void CombatSession::click(QString button, double between) {
    const std::array args{between};
    rustRun(rust::SessionMethod::Click, args,
            [&](rust::SessionOp op, const double *a, double *, const std::exception_ptr &) {
                if (op == rust::SessionOp::InputClick)
                    context_.input.click({}, a[0], button);
                else
                    fail("Rust 战斗鼠标宿主操作无效");
            });
}
QString CombatSession::hotkey(Skill skill) const {
    QString result;
    const std::array args{double(int(skill))};
    rust::sessionRun(rust::SessionMethod::Hotkey, args,
                     [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                         switch (op) {
                         case rust::SessionOp::ReadHotkey: {
                             const char *names[]{"Resonance Key", "Echo Key", "Liberation Key"};
                             const char *fallbacks[]{"e", "r", "q"};
                             result = context_.hotkey(QString::fromUtf8(names[int(a[0])]),
                                                      QString::fromUtf8(fallbacks[int(a[0])]));
                             break;
                         }
                         case rust::SessionOp::ExtraHotkey: {
                             result = "4";
                             break;
                         }
                         default:
                             fail("Rust Hotkey 宿主操作无效");
                         }
                     });
    return result;
}
void CombatSession::watchdog() { rustRun(rust::SessionMethod::Watchdog); }
void CombatSession::nextFrame() { rustRun(rust::SessionMethod::NextFrame); }
void CombatSession::sleep(double seconds) {
    const std::array args{seconds};
    rustRun(rust::SessionMethod::Sleep, args);
}
void CombatSession::refreshObservation() { rustRun(rust::SessionMethod::RefreshObservation); }
void CombatSession::workshopCheckpoint() { rustRun(rust::SessionMethod::WorkshopCheckpoint); }
bool CombatSession::hasCd(Skill skill, int index) {
    const std::array args{double(int(skill)), double(index)};
    return rustRun(rust::SessionMethod::HasCd, args) != 0;
}
double CombatSession::cooldown(Skill skill, int index) {
    const std::array args{double(int(skill)), double(index)};
    return rustRun(rust::SessionMethod::Cooldown, args);
}
bool CombatSession::feature(const QString &name, double threshold, const QString &box) {
    MatchOptions options;
    options.threshold = threshold;
    return rustRun(rust::SessionMethod::Feature, {},
                   [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                       switch (op) {
                       case rust::SessionOp::FeatureBoxEmpty: {
                           out[0] = box.isEmpty();
                           break;
                       }
                       case rust::SessionOp::FeatureSearchBox: {
                           options.search = vision_.box(box);
                           break;
                       }
                       case rust::SessionOp::FindFeature: {
                           out[0] = bool(context_.find(name, options));
                           break;
                       }
                       default:
                           fail("Rust Feature 宿主操作无效");
                       }
                   }) != 0;
}
QString CombatSession::bestInBox(const QString &box, const QStringList &names, double threshold) {
    QString result;
    std::optional<Match> match;
    const std::array args{threshold};
    rustRun(rust::SessionMethod::BestInBox, args,
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::CandidateNameCount: {
                    out[0] = double(names.size());
                    break;
                }
                case rust::SessionOp::FindCandidate: {
                    match = context_.find(names.at(int(a[0])),
                                          {.threshold = threshold, .search = vision_.box(box)});
                    out[0] = match.has_value();
                    break;
                }
                case rust::SessionOp::CandidateConfidence: {
                    out[0] = match->confidence;
                    break;
                }
                case rust::SessionOp::StoreBestCandidate: {
                    result = names.at(int(a[0]));
                    break;
                }
                default:
                    fail("Rust BestInBox 宿主操作无效");
                }
            });
    return result;
}
double CombatSession::whiteRatio(QSize reference, QRect area, cv::Scalar lower, bool hc) {
    return colorPercentage(
        context_.frame, Templates::anchored(area, reference, {context_.frame.cols, context_.frame.rows}, hc),
        lower, {255, 255, 255});
}
bool CombatSession::available(Skill skill, int index, bool checkColor, bool checkCd) {
    const std::array args{double(int(skill)), double(index), double(checkColor), double(checkCd)};
    const bool ready = rustRun(rust::SessionMethod::Available, args) != 0;
    if (checkColor && checkCd && index < 0 && context_.recognitionMonitorEnabled && context_.recognitionMonitorEnabled())
        context_.recognitionSample({{skillMonitorName(skill), ready ? QStringLiteral("可用") : QString{}}});
    return ready;
}
double CombatSession::highlighted(Skill skill) { return vision_.white("box_" + skillName(skill)); }
void CombatSession::recordSwitchInput(size_t mode) {
    const auto sent = nowNs();
    switchSentAt_[mode] = sent;
    if (context_.frameCapturedAt <= 0 || context_.frameCapturedAt > sent) return;
    auto &samples = switchFrameInput_[mode];
    samples.append((sent - context_.frameCapturedAt) / 1e6);
    if (samples.size() > 128) samples.removeFirst();
}
void CombatSession::recordSwitchConfirmation(size_t mode) {
    auto &sent = switchSentAt_[mode];
    if (!sent || context_.frameCapturedAt < sent) return;
    auto &samples = switchConfirm_[mode];
    samples.append((context_.frameCapturedAt - sent) / 1e6);
    if (samples.size() > 128) samples.removeFirst();
    sent = 0;
}
QJsonObject CombatSession::workshopCommand(QJsonObject command) {
    if (command["op"] == "mark_switch") {
        if (command["sequence"].toString() == QString::number(context_.frameVersion))
            workshopSwitchMarked_ = context_.frameVersion;
        return {};
    }
    if (command["op"] != "verify_switch") {
        if (command["op"] == "key" && command["down"].toBool()) {
            if (workshopSwitchMarked_ && workshopSwitchMarked_ == context_.frameVersion) recordSwitchInput(1);
            workshopSwitchMarked_ = 0;
        }
        return context_.input.workshopCommand(std::move(command));
    }
    const auto sample = observeBattle(rust::ReadBattleHud);
    const auto sequence = QString::number(sample.sequence);
    if (sample.hud != rust::BattleSignal::Present || sample.partySize != command["size"].toInt()
        || sample.current != command["target"].toInt(-1) || command["sequence"] != sequence)
        return {{"state", 0}};
    const auto state = rust::okww_rs_switch_evidence(command["sent"].toString().toULongLong(),
        command["first"].toString().toULongLong(), sample.sequence);
    if (state == 2 && command["arrival"].toBool(true)) recordSwitchConfirmation(1);
    return {{"state", int(state)}, {"sequence", sequence}};
}
rust::BattleObservation CombatSession::observeBattle(uint32_t request, const FreezeTimeline *timeline) {
    using Signal = rust::BattleSignal;
    rust::BattleObservation result;
    std::array<double, 4> cooldownSeconds{};
    if (context_.frame.empty())
        return result;
    result.sequence = context_.frameVersion;
    // Evidence provenance: monotonic timestamp and usability flag for the Rust state machine.
    result.ts_ns = uint64_t(nowNs());
    result.valid = context_.frameVersion != 0 ? 1 : 0;
    // A capture restart resets the frame counter. Hand the new pipeline its own id so
    // Rust can drop sequence bookkeeping that belongs to the previous session.
    if (context_.frameVersion < lastObservedFrameVersion_)
        ++captureSessionId_;
    lastObservedFrameVersion_ = context_.frameVersion;
    result.captureSessionId = captureSessionId_;
    result.combatOutConfirmed = combatOutConfirmed_;
    const auto signal = [](bool present) { return present ? Signal::Present : Signal::Absent; };
    const auto hud = vision_.party();
    result.hud = signal(hud.visible);
    result.current = hud.current;
    result.partySize = uint8_t(hud.size);
    if (request & rust::ReadBattleTarget) {
        const auto selected = std::find_if(party_.cbegin(), party_.cend(),
                                           [](const auto &member) { return member->state.current; });
        const auto *python = dynamic_cast<PythonTeamMacro *>(macro_.get());
        const bool allowShort = selected != party_.cend() &&
            (python ? python->usesShortTarget(**selected) : partyDefinitions_.value((*selected)->state.index).shortTarget);
        const auto target = vision_.targetObservation(allowShort, true);
        result.target = signal(target.locked);
        result.targetExtended = target.extended;
    }
    if ((request & rust::ReadBattleHealth) ||
        ((request & rust::ReadBattleHealthIfUnlocked) && result.target != Signal::Present))
        result.health = signal(healthBar());
    if (hud.visible && hud.current >= 0 && hud.current < int(party_.size()) && (timeline || !inLiberation)) {
        if (request & rust::ReadBattleConcerto) {
            result.concerto = float(concerto(*party_[size_t(hud.current)]));
            // A blank, obscured, or unrecognized ring cannot establish a zero reading.
            result.concertoKnown = result.concerto > 0;
        }
        if (request & rust::ReadBattleSkills) {
            vision_.refreshCooldowns(hud.current);
            const auto nowSeconds = now();
            for (const auto skill : {Skill::Resonance, Skill::Echo, Skill::Liberation, Skill::ExtraAction}) {
                const auto index = size_t(skill);
                const bool lit = highlighted(skill) > 0;
                if (lit) result.skillHighlighted |= uint8_t(1 << index);
                if (skill != Skill::ExtraAction)
                    cooldownSeconds[index] = vision_.cooldown(skill, hud.current, timeline ? *timeline : freezes, nowSeconds);
                const bool cooling = cooldownSeconds[index] > 0.2;
                if (cooling || lit) result.skillStates[index] = signal(!cooling);
            }
        }
    }
    if (context_.recognitionMonitorEnabled && context_.recognitionMonitorEnabled()) {
        auto current = hud.visible && hud.current >= 0 && hud.current < int(party_.size())
            ? party_[size_t(hud.current)]->state.name : QString{};
        if (current == "unknown") current.clear();
        QJsonObject values{{"当前角色", current}, {"队伍人数", hud.visible ? QString::number(hud.size) : QString{}}};
        if (request & rust::ReadBattleTarget)
            values["锁定目标"] = result.target == Signal::Present ? QStringLiteral("已锁定") : QString{};
        if ((request & rust::ReadBattleHealth) ||
            ((request & rust::ReadBattleHealthIfUnlocked) && result.target != Signal::Present))
            values["敌人血条"] = result.health == Signal::Present ? QStringLiteral("已识别") : QString{};
        if (request & rust::ReadBattleConcerto)
            values["协奏"] = result.concertoKnown ? QString::number(qRound(result.concerto * 100)) + "%" : QString{};
        if (request & rust::ReadBattleSkills) {
            for (const auto skill : {Skill::Resonance, Skill::Echo, Skill::Liberation, Skill::ExtraAction}) {
                const auto state = result.skillStates[size_t(skill)];
                values[skillMonitorName(skill)] = state == Signal::Unknown ? QString{} :
                    state == Signal::Present ? QStringLiteral("可用") :
                    QString::number(cooldownSeconds[size_t(skill)], 'f', 1) + " 秒";
            }
        }
        context_.recognitionSample(std::move(values));
    }
    return result;
}

QJsonObject CombatSession::workshopVisionObservation(const QString &group, const QJsonArray &animationFreezes) {
    using Signal = rust::BattleSignal;
    if (group == "skill_white") {
        QJsonObject ratios;
        for (const auto *name : {"box_resonance", "box_echo", "box_liberation", "edge_levitator"})
            ratios[name] = vision_.white(name);
        return ratios;
    }
    if (group == "target" || group == "health" || group == "battle") {
        const auto frame = observeBattle(group == "target" ? rust::ReadBattleTarget :
            group == "health" ? rust::ReadBattleHealth : rust::ReadBattleTarget | rust::ReadBattleHealthIfUnlocked);
        QJsonObject result;
        // Evidence provenance for the Rust-owned combat state machine:
        // sequence = capture frame id, ts_ns = monotonic clock (ns), valid = frame usable.
        // valid=false must never be read as "out of combat"; it only means "no usable frame".
        result["sequence"] = QString::number(frame.sequence);
        result["frame_seq"] = QString::number(frame.sequence);
        result["ts_ns"] = double(frame.ts_ns);
        result["valid"] = frame.sequence != 0;
        result["capture_session_id"] = QString::number(frame.captureSessionId);
        result["combat_out_confirmed"] = frame.combatOutConfirmed != 0;
        if (frame.target != Signal::Unknown)
            result["locked"] = frame.target == Signal::Present;
        if (frame.health != Signal::Unknown)
            result["visible"] = frame.health == Signal::Present;
        return result;
    }
    const auto hud = vision_.party();
    if (!hud.visible || hud.current < 0 || hud.current >= int(party_.size())) {
        if (group == "concerto") return {{"index", -1}, {"value", QJsonValue()}};
        if (group != "skills") return {};
        return {{"index", -1}, {"states", QJsonObject{}}, {"cooldowns", QJsonObject{}},
                {"highlighted", QJsonObject{{"resonance", 0}, {"echo", 0}, {"liberation", 0}, {"extra_action", 0}}}};
    }
    if (group == "concerto") {
        const auto observation = observeBattle(rust::ReadBattleConcerto);
        if (observation.concertoKnown)
            return {{"index", observation.current}, {"value", observation.concerto}};
        return {{"index", observation.current}, {"value", QJsonValue()}};
    }
    if (group != "skills" || animationFreezes.size() > 2048)
        return {};
    const double capturedAt = now();
    FreezeTimeline workshopTimeline;
    for (const auto &entry : animationFreezes) {
        const auto freeze = entry.toObject();
        const double age = freeze["age"].toDouble(-1), duration = freeze["duration"].toDouble(-1);
        const auto threshold = freeze["threshold"];
        if (age < 0 || duration < 0 || duration > 600 || !threshold.isDouble())
            return {};
        workshopTimeline.add(capturedAt, capturedAt - age, duration, threshold.toDouble());
    }
    const auto sample = observeBattle(rust::ReadBattleSkills | rust::ReadBattleConcerto, &workshopTimeline);
    QJsonObject highlightedValues, cooldownValues, states;
    const auto &observed = vision_.cooldowns();
    for (const auto skill : {Skill::Resonance, Skill::Echo, Skill::Liberation, Skill::ExtraAction}) {
        const auto index = size_t(skill);
        highlightedValues[skillName(skill)] = (sample.skillHighlighted & (1 << index)) != 0 ? 1 : 0;
        const auto state = sample.skillStates[index];
        states[skillName(skill)] = state == Signal::Unknown ? QJsonValue() : QJsonValue(state == Signal::Present);
    }
    const double readyAt = now();
    for (auto it = observed.cbegin(); it != observed.cend(); ++it) {
        QJsonObject member;
        for (const auto skill : {Skill::Resonance, Skill::Echo, Skill::Liberation})
            member[skillName(skill)] = vision_.cooldown(skill, it.key(), workshopTimeline, readyAt);
        cooldownValues[QString::number(it.key())] = member;
    }
    return {{"index", hud.current}, {"highlighted", highlightedValues}, {"cooldowns", cooldownValues},
            {"states", states}, {"concerto", sample.concertoKnown ? QJsonValue(double(sample.concerto)) : QJsonValue()}};
}
cv::Mat CombatSession::imageRegion(QSize reference, QRect area, bool hc) {
    const auto r = Templates::anchored(area, reference, {context_.frame.cols, context_.frame.rows}, hc);
    const std::array args{double(r.x()),
                          double(r.y()),
                          double(r.right()),
                          double(r.bottom()),
                          double(context_.frame.cols),
                          double(context_.frame.rows)};
    cv::Mat result;
    rustRun(rust::SessionMethod::ImageRegion, args,
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::ExtractRegionImage: {
                    result = context_.frame(cv::Rect(r.x(), r.y(), r.width(), r.height()));
                    break;
                }
                default:
                    fail("Rust ImageRegion 宿主操作无效");
                }
            });
    return result;
}
bool CombatSession::featureInRegion(const QString &name, QSize reference, QRect area, double threshold) {
    return bool(context_.find(
        name,
        {.threshold = threshold,
         .search = Templates::anchored(area, reference, {context_.frame.cols, context_.frame.rows}, true)}));
}
int CombatSession::segmentedGauge(QSize reference, QRect area, ColorRange color, int segments,
                                  int minFrequency, int maxFrequency, double minAmplitude) {
    const auto r = Templates::anchored(area, reference, {context_.frame.cols, context_.frame.rows}, true);
    const std::array args{double(r.x()),
                          double(r.y()),
                          double(r.right()),
                          double(r.bottom()),
                          double(context_.frame.cols),
                          double(context_.frame.rows)};
    return int(rustRun(rust::SessionMethod::SegmentedGauge, args,
                       [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                           switch (op) {
                           case rust::SessionOp::MeasureSegmentedGauge: {
                               out[0] = segmentedGaugeValue(
                                   context_.frame(cv::Rect(r.x(), r.y(), r.width(), r.height())), color,
                                   segments, minFrequency, maxFrequency, minAmplitude);
                               break;
                           }
                           default:
                               fail("Rust SegmentedGauge 宿主操作无效");
                           }
                       }));
}
double CombatSession::concerto(Character &character) {
    std::array<double, 6> before{};
    double cached = 0;
    QJsonObject saved;
    const auto value = rustRun(rust::SessionMethod::Concerto, {},
                   [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                       switch (op) {
                       case rust::SessionOp::CaptureConcertoState: {
                           before = concerto_.fullAreas();
                           cached = character.state.currentCon;
                           break;
                       }
                       case rust::SessionOp::DetectConcerto: {
                           out[0] = concerto_.detect(context_.frame, character.state);
                           break;
                       }
                       case rust::SessionOp::RestoreConcertoCache: {
                           character.state.currentCon = cached;
                           break;
                       }
                       case rust::SessionOp::BeforeCalibrationArea: {
                           out[0] = before.at(size_t(a[0]));
                           break;
                       }
                       case rust::SessionOp::CurrentCalibrationArea: {
                           out[0] = concerto_.fullAreas().at(size_t(a[0]));
                           break;
                       }
                       case rust::SessionOp::StoreCalibrationArea: {
                           saved[QString::number(int(a[0]))] = a[1];
                           break;
                       }
                       case rust::SessionOp::WriteCalibration: {
                           writeJson(calibrationPath_, saved);
                           break;
                       }
                       default:
                           fail("Rust Concerto 宿主操作无效");
                       }
                   });
    if (character.state.current && context_.recognitionMonitorEnabled && context_.recognitionMonitorEnabled())
        context_.recognitionSample({{"协奏", value > 0 ? QString::number(qRound(value * 100)) + "%" : QString{}}});
    return value;
}
bool CombatSession::healthBar() { return rustRun(rust::SessionMethod::HealthBar) != 0; }
double CombatSession::concertoAreaRatio(Character &character) {
    QRect box;
    return rustRun(rust::SessionMethod::ConcertoAreaRatio, {},
                   [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                       switch (op) {
                       case rust::SessionOp::CharacterRing: {
                           out[0] = character.state.ringIndex;
                           break;
                       }
                       case rust::SessionOp::CallCharacterConcerto: {
                           out[0] = concerto(character);
                           break;
                       }
                       case rust::SessionOp::CurrentCalibrationArea: {
                           out[0] = concerto_.fullAreas().at(size_t(a[0]));
                           break;
                       }
                       case rust::SessionOp::BuildConcertoRegion: {
                           box = Concerto::region({context_.frame.cols, context_.frame.rows});
                           break;
                       }
                       case rust::SessionOp::ConcertoRegionInside: {
                           out[0] = QRect(0, 0, context_.frame.cols, context_.frame.rows).contains(box);
                           break;
                       }
                       case rust::SessionOp::FrameSize: {
                           out[0] = context_.frame.cols;
                           out[1] = context_.frame.rows;
                           break;
                       }
                       case rust::SessionOp::CountConcertoRing: {
                           out[0] = countRing(
                                        context_.frame(cv::Rect(box.x(), box.y(), box.width(), box.height())),
                                        concertoColors().at(size_t(a[0])), a[1])
                                        .area;
                           break;
                       }
                       default:
                           fail("Rust ConcertoAreaRatio 宿主操作无效");
                       }
                   });
}
bool CombatSession::visibleTarget() { return vision_.hasTarget(false, false); }
bool CombatSession::targetEnemy() { return rustRun(rust::SessionMethod::TargetEnemy) != 0; }
bool CombatSession::targetLocked() { return rustRun(rust::SessionMethod::TargetLocked) != 0; }
bool CombatSession::checkBreak() { return rustRun(rust::SessionMethod::CheckBreak) != 0; }
bool CombatSession::macroBreakPrompt() { return rustRun(rust::SessionMethod::MacroBreakPrompt) != 0; }
bool CombatSession::visibleBreakPrompt(double threshold) {
    const std::array args{threshold};
    return rustRun(rust::SessionMethod::VisibleBreakPrompt, args) != 0;
}
bool CombatSession::breakF(bool force) {
    const std::array args{double(force)};
    return rustRun(rust::SessionMethod::BreakF, args) != 0;
}
bool CombatSession::combatActive() { return rustRun(rust::SessionMethod::CombatActive) != 0; }
void CombatSession::checkCombat() { rustRun(rust::SessionMethod::CheckCombat); }
void CombatSession::resetCombat() {
    lastHealthSeen_ = -1;
    supportHandoffTarget_ = -1;
    downedCandidateIndex_ = -1;
    downedCount_ = 0;
    downedSince_ = -1;
    downedFrameSeq_ = 0;
    confirmingDowned_ = false;
    downedAliveCooldownUntil_.fill(-1);
    rustRun(rust::SessionMethod::ResetCombat);
}
void CombatSession::updatePortraits() { rustRun(rust::SessionMethod::UpdatePortraits); }
void CombatSession::switchNext(Character &previous, bool freeIntro, bool targetLowCon,
                               const SwitchAction &post) {
    const auto *pythonMacro = dynamic_cast<PythonTeamMacro *>(macro_.get());
    const bool healer =
        pythonMacro ? pythonMacro->isHealer(previous) : (previous.state.role == Role::Healer);
    if (!freeIntro && !healer) {
        double con = previous.currentCon();
        for (int i = 0; i < 3 && con >= 0.85 && con < 1.0 && !inLiberation; ++i) {
            previous.normalAttacks(0.2);
            context_.refresh();
            con = previous.currentCon();
        }
    }
    Character *target = nullptr;
    std::vector<SwitchCandidate> candidates;
    SwitchDecision decision{};
    const std::array args{double(freeIntro), double(targetLowCon)};
    rustRun(rust::SessionMethod::SwitchNext, args,
            [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case rust::SessionOp::PreviousCon: {
                    out[0] = previous.currentCon();
                    break;
                }
                case rust::SessionOp::ClearCandidates: {
                    std::vector<SwitchCandidate>{}.swap(candidates);
                    break;
                }
                case rust::SessionOp::PythonPriority: {
                    const auto value = dynamic_cast<PythonTeamMacro *>(macro_.get())
                                           ->priority(*party_.at(size_t(a[0])), a[1] != 0, a[2] != 0);
                    out[0] = value.has_value();
                    out[1] = value.value_or(0);
                    break;
                }
                case rust::SessionOp::NativeMacroPriority: {
                    const auto value = macro_->priority(*party_.at(size_t(a[0])), a[1] != 0);
                    out[0] = value.has_value();
                    out[1] = value.value_or(0);
                    break;
                }
                case rust::SessionOp::BuiltinPriority: {
                    out[0] = party_.at(size_t(a[0]))->switchPriority(&previous, a[1] != 0, a[2] != 0);
                    break;
                }
                case rust::SessionOp::AppendCandidate: {
                    const auto &member = party_.at(size_t(a[0]))->state;
                    if (!vision_.downedMember(member.index, member.name))
                        candidates.push_back({&member, int(a[1])});
                    break;
                }
                case rust::SessionOp::ChooseDecision: {
                    const auto timestamp = now();
                    const bool intro = a[0] != 0;
                    if (!macro_ && candidates.size() >= 1) {
                        const auto offFieldSeconds = [&](const CharacterState &c) {
                            const double since = std::max(c.lastSwitch, combatStart);
                            return since > 0. ? freezes.elapsed(timestamp, since) : 0.;
                        };
                        constexpr int kStarvePriority = int(SwitchPriority::Must) + 50;
                        for (auto &entry : candidates) {
                            const double starved = offFieldSeconds(*entry.character);
                            if (starved > 70. && entry.priority < kStarvePriority) {
                                entry.priority = kStarvePriority;
                            } else if (starved > 40. && entry.priority < int(SwitchPriority::Normal)) {
                                entry.priority = int(SwitchPriority::Normal);
                            }
                            if (entry.character->role == Role::MainDps &&
                                previous.state.role != Role::MainDps && starved > 25. &&
                                entry.priority < kStarvePriority) {
                                entry.priority = kStarvePriority;
                            }
                        }
                    }
                    decision = chooseSwitch(previous.state, candidates, intro, freezes, timestamp);
                    const bool remote = remoteDesktopCombat();
                    if (!macro_ && !intro && supportHandoffTarget_ == previous.state.index &&
                        previous.state.role != Role::MainDps && decision.index != previous.state.index) {
                        const auto chosen = std::find_if(candidates.begin(), candidates.end(), [&](const auto &entry) {
                            return entry.character->index == decision.index;
                        });
                        std::vector<SwitchCandidate> damage;
                        if (chosen != candidates.end() && chosen->character->role != Role::MainDps) {
                            for (const auto &entry : candidates)
                                if (entry.character->role == Role::MainDps && entry.priority > 0 &&
                                    (entry.priority == chosen->priority || (remote && entry.priority >= 200)) &&
                                    (!entry.character->switchCoolingDown(freezes, timestamp) ||
                                     chosen->character->switchCoolingDown(freezes, timestamp)))
                                    damage.push_back(entry);
                        }
                        if (!damage.empty()) {
                            decision = chooseSwitch(previous.state, damage, false, freezes, timestamp);
                            decision.reason = "辅助切换后回到主输出";
                        }
                    }
                    if (!macro_ && !intro && decision.index != previous.state.index &&
                        previous.state.lastSwitchIn >= 0. &&
                        freezes.elapsed(timestamp, previous.state.lastSwitchIn) < 2.0) {
                        const auto chosen = std::find_if(candidates.begin(), candidates.end(), [&](const auto &entry) {
                            return entry.character->index == decision.index;
                        });
                        if (chosen != candidates.end() && chosen->priority < int(SwitchPriority::Must)) {
                            decision.index = previous.state.index;
                            decision.reason = "在场未满2秒继续平A攒协奏";
                        }
                    }
                    out[0] = decision.index;
                    break;
                }
                case rust::SessionOp::LogSwitch: {
                    log(QString("%1 → %2：%3")
                            .arg(previous.state.index + 1)
                            .arg(decision.index + 1)
                            .arg(decision.reason));
                    break;
                }
                case rust::SessionOp::DecisionMatchesPrevious: {
                    out[0] = decision.index == previous.state.index;
                    break;
                }
                case rust::SessionOp::DisposeCandidates: {
                    std::vector<SwitchCandidate>{}.swap(candidates);
                    break;
                }
                case rust::SessionOp::ClearTarget: {
                    target = nullptr;
                    break;
                }
                case rust::SessionOp::SetTarget: {
                    target = party_.at(size_t(a[0])).get();
                    break;
                }
                case rust::SessionOp::PreviousNormalAttack: {
                    previous.normalAttacks(a[0]);
                    break;
                }
                case rust::SessionOp::ApplyIntro: {
                    applyIntro(previous.state, target->state, a[0] != 0);
                    break;
                }
                case rust::SessionOp::TargetSkipCheck: {
                    out[0] = target->skipSwitchCombatCheck(a[0] != 0);
                    break;
                }
                case rust::SessionOp::PreviousIndex: {
                    out[0] = previous.state.index;
                    break;
                }
                case rust::SessionOp::PreviousConFull: {
                    out[0] = previous.isConFull();
                    break;
                }
                case rust::SessionOp::PreviousCheckF: {
                    out[0] = previous.checkFOnSwitch;
                    break;
                }
                case rust::SessionOp::TargetWaitSwitch: {
                    out[0] = target->waitSwitch();
                    break;
                }
                case rust::SessionOp::TapTargetIndex: {
                    recordSwitchInput(0);
                    tap(QString::number(target->state.index + 1), 0., -1., a[0]);
                    break;
                }
                case rust::SessionOp::SwitchFrameSequence: {
                    out[0] = double(context_.frameVersion);
                    break;
                }
                case rust::SessionOp::TargetIndex: {
                    out[0] = target->state.index;
                    break;
                }
                case rust::SessionOp::TargetDowned: {
                    out[0] = vision_.downedMember(target->state.index, target->state.name);
                    break;
                }
                case rust::SessionOp::PreviousSwitchOut: {
                    supportHandoffTarget_ = a[0] == 0 && previous.state.role != Role::MainDps &&
                                                   target->state.role != Role::MainDps ? target->state.index : -1;
                    previous.switchOut(a[0] != 0);
                    break;
                }
                case rust::SessionOp::SetTargetCurrent: {
                    recordSwitchConfirmation(0);
                    target->state.current = true;
                    break;
                }
                case rust::SessionOp::SetTargetSwitchIn: {
                    target->state.lastSwitchIn = a[0];
                    break;
                }
                case rust::SessionOp::FreezeSwitchIntro: {
                    freezes.add(now(), now(), target->introDuration(), -100);
                    break;
                }
                case rust::SessionOp::SetPreviousOutro: {
                    previous.state.lastOutro = a[0];
                    break;
                }
                case rust::SessionOp::HasSwitchPost: {
                    out[0] = bool(post);
                    break;
                }
                case rust::SessionOp::RunSwitchPost: {
                    post(*target, a[0] != 0);
                    break;
                }
                default:
                    fail("Rust 角色切换宿主操作无效");
                }
            });
}
void CombatSession::switchHealer() { rustRun(rust::SessionMethod::SwitchHealer); }
void CombatSession::performCurrent() { rustRun(rust::SessionMethod::PerformCurrent); }
bool CombatSession::confirmDownedTeammateWithoutPopup() {
    if (!combatScope_ || !engaged_ || inLiberation || confirmingDowned_ || party_.size() < 2)
        return false;
    const auto hud = vision_.party();
    const double t = now();
    if (!hud.visible || hud.current < 0 || hud.current >= int(party_.size()) || hud.size < 2) {
        downedCandidateIndex_ = -1;
        downedCount_ = 0;
        downedSince_ = -1;
        return false;
    }
    const auto &current = *party_[size_t(hud.current)];
    if (current.state.lastSwitchIn >= 0 && freezes.elapsed(t, current.state.lastSwitchIn) < 1.5)
        return false;
    int downedIdx = -1;
    for (int i = 0; i < int(party_.size()); ++i) {
        if (i == hud.current) continue;
        if (i < int(downedAliveCooldownUntil_.size()) && t < downedAliveCooldownUntil_[size_t(i)]) continue;
        const auto &member = party_[size_t(i)]->state;
        if (member.switchCoolingDown(freezes, t)) continue;
        if (vision_.downedMember(member.index, member.name)) {
            downedIdx = i;
            break;
        }
    }
    if (downedIdx < 0) {
        downedCandidateIndex_ = -1;
        downedCount_ = 0;
        downedSince_ = -1;
        return false;
    }
    if (downedCandidateIndex_ != downedIdx) {
        downedCandidateIndex_ = downedIdx;
        downedCount_ = 1;
        downedSince_ = t;
        downedFrameSeq_ = context_.frameVersion;
        return false;
    }
    if (downedFrameSeq_ == context_.frameVersion)
        return false;
    downedFrameSeq_ = context_.frameVersion;
    ++downedCount_;
    if (downedCount_ < 2 || t - downedSince_ < 1.0)
        return false;

    confirmingDowned_ = true;
    struct Guard {
        bool &flag;
        ~Guard() { flag = false; }
    } guard{confirmingDowned_};
    downedCandidateIndex_ = -1;
    downedCount_ = 0;
    downedSince_ = -1;

    context_.input.release();
    log(QString("检测到 %1 号位持续倒地，尝试切人确认…").arg(downedIdx + 1));
    const double deadline = now() + 1.2;
    double lastTap = -1;
    while (now() < deadline) {
        const double curNow = now();
        if (lastTap < 0 || curNow - lastTap >= 0.25) {
            lastTap = curNow;
            context_.input.key(QString::number(party_[size_t(downedIdx)]->state.index + 1), 0.05);
        }
        context_.execution.wait(0.05);
        context_.refresh();
        if (vision_.deathDialog())
            return true;
        const auto nextHud = vision_.party();
        if (nextHud.visible && nextHud.current == downedIdx) {
            party_[size_t(hud.current)]->switchOut(false);
            party_[size_t(downedIdx)]->state.current = true;
            party_[size_t(downedIdx)]->state.lastSwitchIn = now();
            if (downedIdx >= 0 && downedIdx < int(downedAliveCooldownUntil_.size()))
                downedAliveCooldownUntil_[size_t(downedIdx)] = now() + 5.0;
            log(QString("%1 号位成功切出，确认未阵亡，继续战斗").arg(downedIdx + 1));
            return false;
        }
    }
    if (vision_.deathDialog())
        return true;
    const auto endHud = vision_.party();
    const auto &member = party_[size_t(downedIdx)]->state;
    if (endHud.visible && endHud.current == hud.current && vision_.downedMember(member.index, member.name)) {
        log(QString("%1 号位无复苏药且切人失败，确认阵亡，准备退本复活").arg(downedIdx + 1));
        return true;
    }
    return false;
}

bool CombatSession::runAutoCombat() { return rustRun(rust::SessionMethod::RunAutoCombat) != 0; }
bool CombatSession::active() { return rustRun(rust::SessionMethod::Active) != 0; }
void CombatSession::rustRecover(rust::SessionMethod method, bool realmEntryAtHealPoint,
                                const std::function<void()> &custom) {
    std::optional<Navigation> navigation;
    const std::array args{double(realmEntryAtHealPoint)};
    rustRun(method, args, [&](rust::SessionOp op, const double *a, double *out, const std::exception_ptr &) {
        switch (op) {
        case rust::SessionOp::CreateNavigation:
            navigation.emplace(context_);
            break;
        case rust::SessionOp::InRealm:
            out[0] = navigation->inRealm();
            break;
        case rust::SessionOp::ExitRealm:
            navigation->exitRealm(a[0]);
            break;
        case rust::SessionOp::HealAtBeacon:
            navigation->healAtBeacon();
            break;
        case rust::SessionOp::HasRecovery:
            out[0] = bool(custom);
            break;
        case rust::SessionOp::CustomRecovery:
            custom();
            break;
        default:
            fail("Rust 战斗恢复宿主操作无效");
        }
    });
}
void CombatSession::recoverStartingPopup(bool realmEntryAtHealPoint) {
    rustRecover(rust::SessionMethod::RecoverStartingPopup, realmEntryAtHealPoint);
}
bool CombatSession::combatOnce(const CombatOptions &options) {
    roundChallengeResult_.reset();
    const std::array args{options.waitSeconds,           double(options.required),
                          double(options.target),        double(options.realmEntryAtHealPoint),
                          double(options.useLiberation), options.maximumSeconds};
    return rustRun(rust::SessionMethod::CombatOnce, args,
                   [&](rust::SessionOp op, const double *, double *, const std::exception_ptr &) {
                       if (op == rust::SessionOp::RecoverDead)
                           rustRecover(rust::SessionMethod::RecoverDead, options.realmEntryAtHealPoint,
                                       options.recover);
                       else
                           fail("Rust 单次战斗宿主操作无效");
                   }) != 0;
}
bool CombatSession::closeRevivalDialog() { return rustRun(rust::SessionMethod::CloseRevivalDialog) != 0; }
} // namespace okww::runtime
