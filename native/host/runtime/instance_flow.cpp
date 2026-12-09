#include "instance_flow.hpp"
#include "workflow_abi.hpp"
#include <opencv2/imgproc.hpp>
namespace okww::runtime {
bool combatIntroVisible(TaskContext &c) {
    return matchingText(c.text(.38, .16, .85, .25),
        "^\\s*(战斗特色|戰鬥特色|Combat\\s+(Features|Characteristics|Style))\\s*$").has_value();
}
bool domainRewardObjective(TaskContext &c) {
    return matchingText(c.text(.02, .19, .29, .47, .7),
        "(?i)^\\s*(?:领\\s*取\\s*奖\\s*励|領\\s*取\\s*獎\\s*勵|Claim\\s+Rewards?)\\s*$").has_value();
}
bool domainCombatObjective(TaskContext &c) {
    return matchingText(c.text(.025, .19, .29, .47, .7),
        "(?i)^\\s*(?:[①②③④⑤]\\s*)?(?:击\\s*败\\s*敌\\s*人|擊\\s*敗\\s*敵\\s*人|Defeat\\s+(?:the\\s+)?enem(?:y|ies))\\s*$").has_value();
}
namespace {
QString clean(QString text) { return text.remove(QRegularExpression("\\s+")); }
bool matches(const QString &pattern, const QString &text) {
    return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption).match(text).hasMatch();
}
QString combine(const QVector<TextLine> &lines) {
    QString value;
    rust::workflowRun(rust::WorkflowMethod::CombineDialog, {},
                      [&](rust::WorkflowOp op, const double *a, double *out) {
                          switch (op) {
                          case rust::WorkflowOp::DialogLineCount: {
                              out[0] = double(lines.size());
                              break;
                          }
                          case rust::WorkflowOp::AppendCleanLine: {
                              value += clean(lines.at(int(a[0])).text);
                              break;
                          }
                          default:
                              fail("Rust CombineDialog 副本界面宿主操作无效");
                          }
                      });
    return value;
}
std::optional<TextLine> exact(const QVector<TextLine> &lines, const QString &pattern) {
    std::optional<TextLine> selected;
    rust::workflowRun(rust::WorkflowMethod::ExactDialog, {},
                      [&](rust::WorkflowOp op, const double *a, double *out) {
                          switch (op) {
                          case rust::WorkflowOp::DialogLineCount: {
                              out[0] = double(lines.size());
                              break;
                          }
                          case rust::WorkflowOp::ExactLineMatch: {
                              out[0] = matches(pattern, clean(lines.at(int(a[0])).text));
                              break;
                          }
                          case rust::WorkflowOp::StoreSelectedLine: {
                              selected = lines.at(int(a[0]));
                              break;
                          }
                          default:
                              fail("Rust ExactDialog 副本界面宿主操作无效");
                          }
                      });
    return selected;
}
} // namespace
RestartDialog restartDialog(const QVector<TextLine> &lines) {
    QString all;
    std::optional<TextLine> cancel, button;
    const auto result = rust::workflowRun(
        rust::WorkflowMethod::RestartDialog, {}, [&](rust::WorkflowOp op, const double *a, double *out) {
            switch (op) {
            case rust::WorkflowOp::JoinDialog: {
                all = combine(lines);
                break;
            }
            case rust::WorkflowOp::FindCancelLine: {
                cancel = exact(lines, "^(?:取消|cancel)$");
                break;
            }
            case rust::WorkflowOp::DialogResource: {
                out[0] = matches("结晶波片|結晶波片|体力|體力|领取奖励|領取獎勵|领取次数|領取次數|waveplate|"
                                 "claimreward|claimlimit",
                                 all);
                break;
            }
            case rust::WorkflowOp::DialogConfirm: {
                out[0] = matches("是否|确定|確定|确认|確認|sure|confirm", all);
                break;
            }
            case rust::WorkflowOp::CancelLineExists: {
                out[0] = cancel.has_value();
                break;
            }
            case rust::WorkflowOp::AdoptCancelLine: {
                button = cancel;
                break;
            }
            case rust::WorkflowOp::FindRestartLine: {
                button = exact(lines, "^(?:重新挑战|再次挑战|重新挑戰|再次挑戰|challengeagain|retrychallenge|"
                                      "restartchallenge)$");
                out[0] = button.has_value();
                break;
            }
            case rust::WorkflowOp::DialogRestart: {
                out[0] = matches("重新挑战|再次挑战|重新挑戰|再次挑戰|challengeagain|restartchallenge", all);
                break;
            }
            case rust::WorkflowOp::FindConfirmLine: {
                button = exact(lines, "^(?:确认|确定|確認|確定|confirm)$");
                out[0] = button.has_value();
                break;
            }
            default:
                fail("Rust RestartDialog 副本界面宿主操作无效");
            }
        });
    return {RestartKind(int(result[0])), button};
}
bool isNestExitText(QString text) {
    return rust::workflowRun(rust::WorkflowMethod::NestExitText, {},
                             [&](rust::WorkflowOp op, const double *a, double *out) {
                                 switch (op) {
                                 case rust::WorkflowOp::MatchExitText: {
                                     out[0] = matches(
                                         "^(?:F[:：]?)?(?:(?:离开|離開|退出)(?:当前|當前)?(?:副本|秘境|挑战|"
                                         "挑戰)|(?:leave|exit)(?:domain|instance|challenge))$",
                                         clean(text));
                                     break;
                                 }
                                 default:
                                     fail("Rust NestExitText 副本界面宿主操作无效");
                                 }
                             })[0] != 0;
}
bool isNestCompleteText(QString text) {
    return rust::workflowRun(rust::WorkflowMethod::NestCompleteText, {},
                             [&](rust::WorkflowOp op, const double *a, double *out) {
                                 switch (op) {
                                 case rust::WorkflowOp::MatchCompleteText: {
                                     out[0] =
                                         matches("(?:梦魔|夢魔|梦魇|夢魘).*(?:已被除|已破除|已净化|已淨化)|(?"
                                                 ":nightmare|nest).*(?:purified|cleared|defeated)",
                                                 clean(text));
                                     break;
                                 }
                                 default:
                                     fail("Rust NestCompleteText 副本界面宿主操作无效");
                                 }
                             })[0] != 0;
}
bool nestExitContext(const QVector<TextLine> &lines) {
    QString all;
    return rust::workflowRun(rust::WorkflowMethod::NestExitContext, {},
                             [&](rust::WorkflowOp op, const double *a, double *out) {
                                 switch (op) {
                                 case rust::WorkflowOp::JoinDialog: {
                                     all = combine(lines);
                                     break;
                                 }
                                 case rust::WorkflowOp::DialogExit: {
                                     out[0] = matches("(?:离开|離開|退出).{0,20}(?:副本|秘境|挑战|挑戰)|(?:"
                                                      "leave|exit).{0,20}(?:domain|instance|challenge)",
                                                      all);
                                     break;
                                 }
                                 case rust::WorkflowOp::DialogExitConfirm: {
                                     out[0] =
                                         matches("是否|确定|確定|确认|確認|进度|進度|sure|progress", all);
                                     break;
                                 }
                                 case rust::WorkflowOp::DialogForbidden: {
                                     out[0] = matches("消耗|结晶波片|結晶波片|贝币|貝幣|星声|星聲|重构|重構|"
                                                      "复苏|復甦|购买|購買|purchase|waveplate|revive",
                                                      all);
                                     break;
                                 }
                                 default:
                                     fail("Rust NestExitContext 副本界面宿主操作无效");
                                 }
                             })[0] != 0;
}
std::optional<TextLine> nestExitConfirmation(const QVector<TextLine> &lines, int width) {
    std::optional<TextLine> selected;
    const std::array args{double(width)};
    rust::workflowRun(rust::WorkflowMethod::NestExitConfirmation, args,
                      [&](rust::WorkflowOp op, const double *a, double *out) {
                          switch (op) {
                          case rust::WorkflowOp::ExitContext: {
                              out[0] = nestExitContext(lines);
                              break;
                          }
                          case rust::WorkflowOp::DialogLineCount: {
                              out[0] = double(lines.size());
                              break;
                          }
                          case rust::WorkflowOp::IsExitConfirmLine: {
                              out[0] = matches("^(?:确认|確認|确定|確定|离开|離開|退出|confirm|leave|exit)$",
                                               clean(lines.at(int(a[0])).text));
                              break;
                          }
                          case rust::WorkflowOp::DialogCenterX: {
                              out[0] = lines.at(int(a[0])).center().x();
                              break;
                          }
                          case rust::WorkflowOp::SelectedLineExists: {
                              out[0] = selected.has_value();
                              break;
                          }
                          case rust::WorkflowOp::DialogLineX: {
                              out[0] = lines.at(int(a[0])).box.x();
                              break;
                          }
                          case rust::WorkflowOp::SelectedLineX: {
                              out[0] = selected->box.x();
                              break;
                          }
                          case rust::WorkflowOp::StoreSelectedLine: {
                              selected = lines.at(int(a[0]));
                              break;
                          }
                          default:
                              fail("Rust NestExitConfirmation 副本界面宿主操作无效");
                          }
                      });
    return selected;
}
RestartAction RestartTracker::step(RestartKind kind, bool hud, bool realm) {
    return RestartAction(rust::okww_rs_restart_step(&state_, int(kind), hud, realm));
}

void settleBossExitDialog(TaskContext &c, bool leaveCompletedDomain) {
    Navigation navigation(c);
    const auto exitButton = [&]() -> std::optional<TextLine> {
        const auto heading = c.text(.30, .38, .70, .57, .65);
        if (!exact(heading, "^(?:确认离开|確認離開|confirm(?:leave|exit))$"))
            return {};
        const auto left = c.text(.23, .58, .48, .70, .65);
        if (restartDialog(left).kind != RestartKind::Restart)
            return {};
        return exact(c.text(.52, .58, .77, .70, .65), "^(?:确认|確認|确定|確定|confirm)$");
    };
    c.refresh();
    auto confirm = exitButton();
    if (!confirm && leaveCompletedDomain && !navigation.inWorld()) {
        if (c.inTeam())
            c.key("esc", .3);
        if (!c.wait([&] {
                if (navigation.inWorld())
                    return true;
                confirm = exitButton();
                return confirm.has_value();
            }, 5., .25))
            throw NavigationFailure("战歌重奏已完成，但未识别到退出确认");
    }
    if (!confirm || navigation.inWorld())
        return;
    c.click(*confirm, 1.);
    const auto retryAfter = c.execution.now() + 2.;
    bool retried = false;
    if (!c.wait([&] {
            if (c.inTeam() && !navigation.inRealm() && !domainRewardObjective(c))
                return true;
            if (leaveCompletedDomain && !retried && c.execution.now() >= retryAfter) {
                // A streamed client can miss the first click. Re-read all three labels
                // from the current frame before sending a second confirmation.
                if (const auto stillOpen = exitButton()) {
                    retried = true;
                    c.click(*stillOpen, 1.);
                }
            }
            return false;
        }, 40., .3))
        throw NavigationFailure("副本退出未完成：尚未确认回到大世界");
    if (c.info) c.info("退出副本", "已确认离开副本");
}

void restartBossDomain(TaskContext &c, const std::function<bool()> &hasEnemyHealth) {
    Navigation navigation(c);
    RestartDialog dialog;
    QVector<TextLine> dialogLines;
    QJsonObject observation;
    QJsonArray sent;
    const double began = c.execution.now();
    const std::array args{double(bool(hasEnemyHealth))};
    rust::workflowRun(rust::WorkflowMethod::RestartBoss, args,
                      [&](rust::WorkflowOp op, const double *a, double *out) {
                          switch (op) {
                          case rust::WorkflowOp::Refresh: {
                              c.refresh();
                              break;
                          }
                          case rust::WorkflowOp::ReadRestartDialog: {
                              dialogLines = c.text(.16, .2, .86, .82, .7);
                              dialog = restartDialog(dialogLines);
                              if (dialog.kind == RestartKind::None && hasEnemyHealth && !c.inTeam()) {
                                  // Keep the original OCR context. Only add button detections
                                  // from the modal and settlement controls.
                                  const auto buttons = gameBox(c.frame, .17, .55, .86, .91);
                                  const auto scaled = c.streamedImage() ? c.textScaled(buttons, .65, 2.)
                                                                       : c.text(buttons, .7);
                                  auto retried = dialogLines;
                                  retried += scaled;
                                  dialog = restartDialog(retried);
                                  dialogLines = std::move(retried);
                              }
                              if (hasEnemyHealth)
                                  observation = {{"frame", QString::number(c.frameVersion)},
                                                 {"dialog_kind", int(dialog.kind)}};
                              out[0] = int(dialog.kind);
                              break;
                          }
                          case rust::WorkflowOp::CombatIntroVisible:
                              out[0] = combatIntroVisible(c);
                              break;
                          case rust::WorkflowOp::CloseCombatIntro:
                              c.clickRelative(.942, .058, .5);
                              break;
                          case rust::WorkflowOp::InTeam: {
                              out[0] = c.inTeam();
                              if (hasEnemyHealth)
                                  observation["party_visible"] = bool(out[0]);
                              break;
                          }
                          case rust::WorkflowOp::NavInRealm: {
                              out[0] = navigation.inRealm();
                              if (hasEnemyHealth)
                                  observation["realm"] = bool(out[0]);
                              break;
                          }
                          case rust::WorkflowOp::Now: {
                              out[0] = c.execution.now();
                              break;
                          }
                          case rust::WorkflowOp::RestartFrame: {
                              out[0] = double(c.frameVersion);
                              break;
                          }
                          case rust::WorkflowOp::RestartPendingModal: {
                              const auto controls = c.frame.empty() ? QRect{} : gameBox(c.frame, .23, .39, .79, .80);
                              static const QRegularExpression modalButton(
                                  "^(?:确认|確認|确定|確定|取消|返回|confirm|cancel)$",
                                  QRegularExpression::CaseInsensitiveOption);
                              out[0] = std::any_of(dialogLines.cbegin(), dialogLines.cend(), [&](const auto &line) {
                                  return controls.contains(line.center().toPoint()) &&
                                         modalButton.match(clean(line.text)).hasMatch();
                              });
                              observation["pending_modal"] = bool(out[0]);
                              break;
                          }
                          case rust::WorkflowOp::RestartWorldMarker: {
                              out[0] = bool(c.find("world_earth_icon", {.threshold = .55, .filter = Filter::White}));
                              observation["world_marker"] = bool(out[0]);
                              break;
                          }
                          case rust::WorkflowOp::RestartRewardObjective: {
                              out[0] = domainRewardObjective(c);
                              if (out[0])
                                  observation["previous_reward_seen"] = true;
                              break;
                          }
                          case rust::WorkflowOp::RestartTimer: {
                              out[0] = -1.;
                              static const QRegularExpression timer("^(\\d{1,2})[:：]([0-5]\\d)(?:[:：.]([0-9]{2}))?$");
                              for (const auto &line : c.text(.435, .106, .565, .177, .78)) {
                                  const auto match = timer.match(clean(line.text));
                                  if (match.hasMatch()) {
                                      out[0] = match.captured(1).toInt() * 60 + match.captured(2).toInt() +
                                               match.captured(3).toInt() / 100.;
                                      break;
                                  }
                              }
                              observation["timer_seconds"] = out[0];
                              break;
                          }
                          case rust::WorkflowOp::EchoHasHealthBar: {
                              out[0] = hasEnemyHealth();
                              observation["enemy_health_visible"] = bool(out[0]);
                              break;
                          }
                          case rust::WorkflowOp::HasInfo: {
                              out[0] = bool(c.info);
                              break;
                          }
                          case rust::WorkflowOp::RestartCompleteInfo: {
                              const QStringList evidence{"", " · 新出现的敌人血条", " · 挑战计时重置"};
                              c.info("再次挑战", "下一轮副本已确认加载完成" + evidence.at(int(a[0])));
                              break;
                          }
                          case rust::WorkflowOp::RestartButtonExists: {
                              out[0] = dialog.button.has_value();
                              break;
                          }
                          case rust::WorkflowOp::ClickRestartButton: {
                              c.click(*dialog.button, a[0]);
                              if (hasEnemyHealth)
                                  sent.append(QJsonObject{{"kind", int(dialog.kind)},
                                                          {"button", dialog.button->text},
                                                          {"frame", QString::number(c.frameVersion)},
                                                          {"elapsed_seconds", c.execution.now() - began}});
                              break;
                          }
                          case rust::WorkflowOp::Key: {
                              c.key("esc", a[1]);
                              break;
                          }
                          case rust::WorkflowOp::Sleep: {
                              c.sleep(a[0]);
                              break;
                          }
                          case rust::WorkflowOp::Throw: {
                              if (hasEnemyHealth && c.diagnostic) {
                                  QJsonArray lines;
                                  for (const auto &line : dialogLines.mid(0, 16))
                                      lines.append(line.json());
                                  c.diagnostic("再次挑战未确认",
                                               {{"last_observation", observation},
                                                {"dialog_ocr", lines},
                                                {"clicks", sent},
                                                {"request_sent", a[1] != 0.},
                                                {"loading_seen", a[2] != 0.},
                                                {"timer_before_restart", a[3]},
                                                {"elapsed_seconds", c.execution.now() - began}});
                              }
                              if (hasEnemyHealth)
                                  throw RestartNavigationFailure(a[1] != 0.
                                      ? "再次挑战未完成：已点击重开，尚未确认下一轮副本加载"
                                      : "再次挑战未完成：未找到可确认的重开按钮");
                              throw NavigationFailure("再次挑战未完成：尚未确认下一轮副本加载");
                              break;
                          }
                          default:
                              fail("Rust RestartBoss 副本界面宿主操作无效");
                          }
                      });
}
bool completedNest(TaskContext &c) {
    QVector<TextLine> lines;
    return rust::workflowRun(rust::WorkflowMethod::CompletedNest, {},
                             [&](rust::WorkflowOp op, const double *a, double *out) {
                                 switch (op) {
                                 case rust::WorkflowOp::ReadCompleteText: {
                                     lines = c.text(.015, .15, .38, .38, .7);
                                     out[0] = double(lines.size());
                                     break;
                                 }
                                 case rust::WorkflowOp::LineIsComplete: {
                                     out[0] = isNestCompleteText(lines.at(int(a[0])).text);
                                     break;
                                 }
                                 default:
                                     fail("Rust CompletedNest 副本界面宿主操作无效");
                                 }
                             })[0] != 0;
}
void leaveNest(TaskContext &c, bool sendEscape) {
    Navigation navigation(c);
    QVector<TextLine> lines, dialogText;
    std::optional<TextLine> button;
    std::optional<Match> feature;
    const std::array args{double(sendEscape)};
    rust::workflowRun(
        rust::WorkflowMethod::LeaveNest, args, [&](rust::WorkflowOp op, const double *a, double *out) {
            switch (op) {
            case rust::WorkflowOp::Now: {
                out[0] = c.execution.now();
                break;
            }
            case rust::WorkflowOp::Checkpoint: {
                c.execution.checkpoint();
                break;
            }
            case rust::WorkflowOp::ExecutionWait: {
                c.execution.wait(a[0]);
                break;
            }
            case rust::WorkflowOp::InvalidCondition: {
                fail("等待条件参数无效");
                break;
            }
            case rust::WorkflowOp::Refresh: {
                c.refresh();
                break;
            }
            case rust::WorkflowOp::NavInWorld: {
                out[0] = navigation.inWorld();
                break;
            }
            case rust::WorkflowOp::ReadCompleteText: {
                lines = c.text(.015, .15, .38, .38, .7);
                out[0] = double(lines.size());
                break;
            }
            case rust::WorkflowOp::LineIsComplete: {
                out[0] = isNestCompleteText(lines.at(int(a[0])).text);
                break;
            }
            case rust::WorkflowOp::ReadNestExitDialog: {
                dialogText = c.text(.2, .25, .82, .78, .7);
                break;
            }
            case rust::WorkflowOp::ReadExitConfirmation: {
                button = nestExitConfirmation(dialogText, c.frame.cols);
                break;
            }
            case rust::WorkflowOp::ExitButtonExists: {
                out[0] = button.has_value();
                break;
            }
            case rust::WorkflowOp::ReadExitContext: {
                out[0] = nestExitContext(dialogText);
                break;
            }
            case rust::WorkflowOp::FindNestConfirmFeature: {
                feature = c.findAny({"confirm_btn_hcenter_vcenter", "confirm_btn_highlight_hcenter_vcenter"},
                                    {.threshold = a[0]});
                out[0] = feature.has_value();
                break;
            }
            case rust::WorkflowOp::FeatureAsExitButton: {
                button = TextLine{feature->name, feature->box, feature->confidence};
                break;
            }
            case rust::WorkflowOp::ClickExitButton: {
                c.click(*button, a[0]);
                break;
            }
            case rust::WorkflowOp::FindExitPrompt: {
                out[0] =
                    bool(c.find("pick_up_f_hcenter_vcenter", {.threshold = a[0], .search = fSearchBox(c)}));
                break;
            }
            case rust::WorkflowOp::ReadExitPromptText: {
                lines = c.text(.59, .34, .94, .67, .7);
                out[0] = double(lines.size());
                break;
            }
            case rust::WorkflowOp::LineIsExit: {
                out[0] = isNestExitText(lines.at(int(a[0])).text);
                break;
            }
            case rust::WorkflowOp::Key: {
                c.key(a[0] == 6 ? "f" : "esc", a[1]);
                break;
            }
            case rust::WorkflowOp::ReadNestExitLines: {
                lines = c.text(.04, .18, .96, .92, .7);
                out[0] = double(lines.size());
                break;
            }
            case rust::WorkflowOp::SelectNestExitLine: {
                button = lines.at(int(a[0]));
                break;
            }
            case rust::WorkflowOp::InTeam: {
                out[0] = c.inTeam();
                break;
            }
            case rust::WorkflowOp::Sleep: {
                c.sleep(a[0]);
                break;
            }
            case rust::WorkflowOp::Throw: {
                throw NavigationFailure("巢穴退出未完成：尚未确认回到大世界");
                break;
            }
            default:
                fail("Rust LeaveNest 副本界面宿主操作无效");
            }
        });
}
} // namespace okww::runtime
