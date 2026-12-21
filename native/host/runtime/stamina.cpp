#include "stamina.hpp"
#include "navigation.hpp"
#include "diagnostics.hpp"
#include "workflow_abi.hpp"
#include "multi_account.hpp"
#include <QCryptographicHash>
#include <QLockFile>
#include <opencv2/imgproc.hpp>
namespace okww::runtime {
QString dailyCubeJournal(const QString &directory, const QString &account) {
    const auto normalized=normalizeAccount(account);
    const auto legacy=directory+"/DailyStaminaUsage.json";
    const auto identity=QString::fromLatin1(QCryptographicHash::hash(normalized.toUtf8(),QCryptographicHash::Sha256).toHex());
    QString path;
    QJsonObject journal;
    QDir().mkpath(directory);
    QLockFile lock(legacy+".accounts.lock");
    if(!lock.tryLock(1000)) fail("体力魔方计数正在更新，请稍后重试");
    rust::workflowRun(rust::WorkflowMethod::AccountCubeJournal,{},[&](rust::WorkflowOp op,const double *,double *out){
        switch(op){
        case rust::WorkflowOp::CubeAccountKnown:out[0]=!normalized.isEmpty();break;
        case rust::WorkflowOp::CubeSelectLegacyPath:path=legacy;break;
        case rust::WorkflowOp::CubeSelectAccountPath:path=directory+"/DailyStaminaUsage-"+identity+".json";break;
        case rust::WorkflowOp::CubeAccountFileExists:out[0]=QFile::exists(path);break;
        case rust::WorkflowOp::CubeLegacyFileExists:out[0]=QFile::exists(legacy);break;
        case rust::WorkflowOp::CubeReadLegacyJournal:journal=readJson(legacy);break;
        case rust::WorkflowOp::CubeLegacyAssigned:out[0]=!journal["migrated_to"].toString().isEmpty();break;
        case rust::WorkflowOp::CubeLegacyAssignedHere:out[0]=journal["migrated_to"].toString()==identity;break;
        case rust::WorkflowOp::CubeCopyLegacyJournal:writeJson(path,journal);break;
        case rust::WorkflowOp::CubeAssignLegacyJournal:journal["migrated_to"]=identity;writeJson(legacy,journal);break;
        default:fail("Rust 账号体力计数宿主无效");
        }
    });
    return path;
}
namespace {
[[noreturn]] void cubeError(int reason) {
    switch (reason) {
    case 400:
        fail("日常体力魔方记录损坏，不执行材料操作");
    case 401:
        fail("日常体力魔方状态无效");
    case 402:
        fail("上次魔方消耗尚未核实，停止自动使用");
    case 403:
        fail("日常体力魔方计数不一致");
    case 404:
        fail("另一任务正在处理体力魔方记录");
    case 405:
        fail("日常体力魔方次数已用尽或待核实");
    case 406:
        fail("当前执行没有可核实的魔方操作");
    case 407:
        fail("体力魔方记录正在使用");
    case 408:
        fail("魔方操作记录已变化，需要核对");
    case 409:
        fail("补充体力界面与已读数量不符，停止自动确认");
    case 410:
        throw ExecutionFailure("补充备用体力后未回到领奖界面", "reserve_stamina_reward_return_unconfirmed");
    case 411:
        throw ExecutionFailure("体力领奖结果未确认，不重复点击消耗按钮", "stamina_reward_spend_unconfirmed");
    case 412:
        fail("魔方操作后体力变化未确认，已保留次数记录并停止继续消耗");
    case 413:
        fail("魔方操作后无法核对库存，已保留次数记录");
    case 414:
        fail("魔方库存变化未确认，已保留次数记录并停止继续消耗");
    case 415:
        throw NavigationFailure("未确认体力领奖界面");
    default:
        fail("魔方记录错误编号无效");
    }
}
int cubeLimit(int value) {
    const std::array args{double(value)};
    return int(rust::workflowRun(rust::WorkflowMethod::CubeLimit, args,
                                 [&](rust::WorkflowOp op, const double *a, double *out) {
                                     switch (op) {
                                     default:
                                         fail("Rust CubeLimit 体力宿主操作无效");
                                     }
                                 })[0]);
}
struct Counter {
    TextLine line;
    int current, maximum;
};
QVector<Counter> counters(const QVector<TextLine> &lines) {
    const QRegularExpression regex("^(\\d+)\\s*/\\s*(\\d+)$");
    QRegularExpressionMatch match;
    int current = 0, maximum = 0;
    bool valid = false;
    QVector<Counter> result;
    rust::workflowRun(
        rust::WorkflowMethod::StaminaCounters, {}, [&](rust::WorkflowOp op, const double *a, double *out) {
            switch (op) {
            case rust::WorkflowOp::StaminaLineCount: {
                out[0] = double(lines.size());
                break;
            }
            case rust::WorkflowOp::ParseStaminaCounter: {
                match = regex.match(QString(lines.at(int(a[0])).text).replace("／", "/").trimmed());
                out[0] = match.hasMatch();
                break;
            }
            case rust::WorkflowOp::ParsedStaminaCounter: {
                bool first = false, second = false;
                current = match.captured(1).toInt(&first);
                maximum = match.captured(2).toInt(&second);
                valid = first && second;
                out[0] = current;
                out[1] = maximum;
                out[2] = valid;
                break;
            }
            case rust::WorkflowOp::AppendStaminaCounter: {
                result.append({lines.at(int(a[0])), current, maximum});
                break;
            }
            default:
                fail("Rust StaminaCounters 体力宿主操作无效");
            }
        });
    return result;
}
int integerValue(const QJsonObject &data, const QString &key, int high) {
    const auto value = data[key];
    const std::array args{double(high)};
    return int(rust::workflowRun(rust::WorkflowMethod::JournalInteger, args,
                                 [&](rust::WorkflowOp op, const double *a, double *out) {
                                     switch (op) {
                                     case rust::WorkflowOp::JournalNumber: {
                                         out[0] = value.toDouble(-1);
                                         break;
                                     }
                                     case rust::WorkflowOp::JournalIsNumber: {
                                         out[0] = value.isDouble();
                                         break;
                                     }
                                     case rust::WorkflowOp::Throw: {
                                         fail("日常体力魔方记录损坏，不执行材料操作");
                                         break;
                                     }
                                     default:
                                         fail("Rust JournalInteger 体力宿主操作无效");
                                     }
                                 })[0]);
}
} // namespace
StaminaValues staminaValues(const QVector<TextLine> &lines) {
    QVector<Counter> entries;
    Counter selected;
    QRegularExpressionMatch match;
    const QRegularExpression reserve("^(?:MAX)?(\\d{1,4})(?:MAX)?$",
                                     QRegularExpression::CaseInsensitiveOption);
    const auto values = rust::workflowRun(
        rust::WorkflowMethod::StaminaValues, {}, [&](rust::WorkflowOp op, const double *a, double *out) {
            switch (op) {
            case rust::WorkflowOp::ReadStaminaCounters: {
                entries = counters(lines);
                out[0] = double(entries.size());
                break;
            }
            case rust::WorkflowOp::CounterMaximum: {
                out[0] = entries.at(int(a[0])).maximum;
                break;
            }
            case rust::WorkflowOp::SelectMainCounter: {
                selected = entries.at(int(a[0]));
                break;
            }
            case rust::WorkflowOp::StaminaLineCount: {
                out[0] = double(lines.size());
                break;
            }
            case rust::WorkflowOp::ParseReserveCounter: {
                match = reserve.match(QString(lines.at(int(a[0])).text).remove(' ').remove(','));
                out[0] = match.hasMatch();
                break;
            }
            case rust::WorkflowOp::ReserveLineBounds: {
                const auto &b = lines.at(int(a[0])).box;
                out[0] = b.x();
                out[1] = b.width();
                out[2] = b.height();
                break;
            }
            case rust::WorkflowOp::MainCounterBounds: {
                out[0] = selected.line.box.x();
                out[1] = selected.line.center().y();
                out[2] = selected.line.box.height();
                break;
            }
            case rust::WorkflowOp::ReserveCenterY: {
                out[0] = lines.at(int(a[0])).center().y();
                break;
            }
            case rust::WorkflowOp::ReserveNumber: {
                out[0] = match.captured(1).toInt();
                break;
            }
            case rust::WorkflowOp::MainCounterCurrent: {
                out[0] = selected.current;
                break;
            }
            default:
                fail("Rust StaminaValues 体力宿主操作无效");
            }
        });
    return {int(values[0]), int(values[1]), int(values[2])};
}
bool resourceBookVisible(TaskContext &c) {
    if(c.inTeam())return false;
    const auto sidebar=c.templates.box("box_gray_book",{c.frame.cols,c.frame.rows});
    if(auto selected=c.find("gray_book_boss_highlight",{.threshold=.86,.search=sidebar})) {
        const auto b=selected->box;cv::Mat hsv,gold;
        cv::cvtColor(c.frame(cv::Rect(b.x(),b.y(),b.width(),b.height())),hsv,cv::COLOR_BGR2HSV);
        cv::inRange(hsv,cv::Scalar(10,55,70),cv::Scalar(50,255,255),gold);
        if(double(cv::countNonZero(gold))/gold.total()>=.04)return true;
    }
    const auto header=gameBox(c.frame,.40,0,.90,.11);
    if(c.find("waveplate_counter_icon_hcenter",{.threshold=.8,.search=header,.grayscale=true}) &&
       c.find("reserve_counter_icon_hcenter",{.threshold=.8,.search=header,.grayscale=true}))return true;
    const auto lines=c.text(.10,.18,.38,.91,.65);
    QSet<QString> categories;
    for(const auto &line:lines) {
        auto text=line.text.simplified();
        if(QRegularExpression("^(无音区|無音區|凝素领域|凝素領域|模拟领域|模擬領域|战歌重奏|戰歌重奏|讨伐强敌|討伐強敵|Tacet\\s*Field|Forgery\\s*Challenge|Simulation\\s*Challenge)$",
            QRegularExpression::CaseInsensitiveOption).match(text).hasMatch())categories.insert(text);
    }
    return categories.size()>=2;
}
static StaminaValues observeStamina(TaskContext &c, bool waitForCounters) {
    QVector<TextLine> lines;
    QJsonArray samples;
    const auto iconCounters = [&]() -> StaminaValues {
        const QString currentIcon="waveplate_counter_icon_hcenter", reserveIcon="reserve_counter_icon_hcenter";
        if(!c.templates.contains(currentIcon) || !c.templates.contains(reserveIcon))return {};
        const auto area=gameBox(c.frame,.40,0,.83,.11);
        const auto findIcon=[&](const QString &name) {
            std::optional<Match> best;
            for(double scale:{1.,.9,1.1}) {
                auto found=c.find(name,{.threshold=.84,.search=area,.templateScale=scale});
                if(found && (!best || found->confidence>best->confidence))best=found;
            }
            return best;
        };
        const auto current=findIcon(currentIcon), reserve=findIcon(reserveIcon);
        if(!current || !reserve || reserve->center().x()>=current->center().x() ||
           std::abs(current->center().y()-reserve->center().y())>c.frame.rows*.018)return {};
        const auto number=[&](const Match &icon) {
            QSet<int> values;
            for(const auto &line:lines) {
                const auto centre=line.center();
                if(centre.x()<icon.box.right()+c.frame.cols*.025 ||
                   centre.x()>icon.box.left()+c.frame.cols*.135 ||
                   std::abs(centre.y()-icon.center().y())>c.frame.rows*.025)continue;
                const auto text=line.text.trimmed();
                if(QRegularExpression("^\\d{1,4}$").match(text).hasMatch())values.insert(text.toInt());
            }
            return values.size()==1 ? *values.cbegin() : -1;
        };
        const int main=number(*current), backup=number(*reserve);
        if(main<0 || backup<0)return {};
        return {main,backup,main+backup};
    };
    const auto record = [&](const QString &mode) {
        QJsonArray entries;
        for(const auto &line:lines)entries.append(line.json());
        samples.append(QJsonObject{{"mode",mode},{"frame_sequence",QString::number(c.frameVersion)},
                                   {"lines",entries}});
        if(samples.size()>8)samples.removeFirst();
    };
    const auto values = rust::workflowRun(rust::WorkflowMethod::ReadStamina, std::array{double(waitForCounters)},
                                          [&](rust::WorkflowOp op, const double *a, double *out) {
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
                                              case rust::WorkflowOp::Refresh: {
                                                  c.refresh();
                                                  break;
                                              }
                                              case rust::WorkflowOp::InvalidCondition: {
                                                  fail("等待条件参数无效");
                                                  break;
                                              }
                                              case rust::WorkflowOp::ReadStaminaText: {
                                                  lines = c.text(.49, 0, .92, .1);
                                                  record("original");
                                                  out[0] = bool(matchingText(lines, "\\d"));
                                                  break;
                                              }
                                              case rust::WorkflowOp::ReadStaminaScaledText: {
                                                  lines = c.textScaled(gameBox(c.frame,.49,0,.92,.1),.6,2);
                                                  record("scaled");
                                                  break;
                                              }
                                              case rust::WorkflowOp::StaminaReadDiagnostic: {
                                                  if(c.diagnostic)c.diagnostic("未识别到完整体力计数",{{"region",QJsonArray{.49,0,.92,.1}},
                                                      {"stamina_samples",samples},{"observation_only",true}});
                                                  break;
                                              }
                                              case rust::WorkflowOp::StaminaTextValues: {
                                                  auto value = staminaValues(lines);
                                                  if(value.current<0)value=iconCounters();
                                                  out[0] = value.current;
                                                  out[1] = value.reserve;
                                                  out[2] = value.total;
                                                  break;
                                              }
                                              case rust::WorkflowOp::HasInfo: {
                                                  out[0] = bool(c.info);
                                                  break;
                                              }
                                              case rust::WorkflowOp::CurrentStaminaInfo: {
                                                  c.info("当前体力", QString::number(int(a[0])));
                                                  break;
                                              }
                                              case rust::WorkflowOp::ReserveStaminaInfo: {
                                                  c.info("备用体力", QString::number(int(a[0])));
                                                  break;
                                              }
                                              default:
                                                  fail("Rust ReadStamina 体力宿主操作无效");
                                              }
                                          });
    return {int(values[0]), int(values[1]), int(values[2])};
}

StaminaValues readStamina(TaskContext &c) {
    return observeStamina(c, true);
}

StaminaSpend planStaminaSpend(StaminaValues before, int once, int remaining, bool exact, bool twice) {
    rust::Spend out{};
    if (!rust::okww_rs_plan_stamina(before.current, before.reserve, before.total, once, remaining, exact,
                                    twice, &out))
        fail("未确认体力数量，停止领奖");
    return {out.used, out.repeat != 0};
}

StaminaSpend claimStamina(TaskContext &c, int once, int remaining, bool exact) {
    if (c.state->staminaConfirmation == TaskState::StaminaConfirmation::Pending) cubeError(411);
    c.state->staminaConfirmation = TaskState::StaminaConfirmation::Ready;
    StaminaValues before;
    std::optional<Match> button;
    QPoint point;
    uint64_t lastRewardFrame = 0;
    const std::array args{double(once), double(remaining), double(exact)};
    const auto result = rust::workflowRun(
        rust::WorkflowMethod::ClaimStamina, args, [&](rust::WorkflowOp op, const double *a, double *out) {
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
            case rust::WorkflowOp::Refresh: {
                c.refresh();
                break;
            }
            case rust::WorkflowOp::InvalidCondition: {
                fail("等待条件参数无效");
                break;
            }
            case rust::WorkflowOp::Sleep: {
                c.sleep(a[0]);
                break;
            }
            case rust::WorkflowOp::HasInfo: {
                out[0] = bool(c.info);
                break;
            }
            case rust::WorkflowOp::Throw: {
                cubeError(int(a[0]));
                break;
            }
            case rust::WorkflowOp::ReadBeforeStamina: {
                if (a[0] != 0.) {
                    const auto after = observeStamina(c, false);
                    out[0] = after.current;
                    out[1] = after.reserve;
                    out[2] = after.total;
                    break;
                }
                before = readStamina(c);
                if (before.current < 0) {
                    const auto prompt = matchingText(
                        c.text(.35, .72, .68, .86, .65),
                        "(?:点击空白处继续|點擊空白處繼續|Click\\s+anywhere\\s+to\\s+continue)");
                    if (prompt) {
                        c.clickRelative(.5, .78, .3);
                        c.refresh();
                        before = readStamina(c);
                    }
                }
                out[0] = before.current;
                out[1] = before.reserve;
                out[2] = before.total;
                break;
            }
            case rust::WorkflowOp::SingleRewardMode: {
                out[0] = c.setting("Reward Claim Mode", "Prefer Double").toString() == "Single";
                break;
            }
            case rust::WorkflowOp::PlanStaminaClaim: {
                const auto plan = planStaminaSpend(before, int(a[0]), int(a[1]), a[2] != 0, a[3] != 0);
                out[0] = plan.used;
                out[1] = plan.repeat;
                break;
            }
            case rust::WorkflowOp::FindRewardButton: {
                button = c.findAny(a[0] != 0 ? QStringList{"cancel_button_hcenter_vcenter",
                                                           "cancel_button_highlight_hcenter_vcenter"}
                                             : QStringList{"confirm_btn_hcenter_vcenter",
                                                           "confirm_btn_highlight_hcenter_vcenter"});
                out[0] = button.has_value();
                break;
            }
            case rust::WorkflowOp::ClaimSign: {
                out[0] = bool(c.find("claim_stamina_sign"));
                break;
            }
            case rust::WorkflowOp::RewardClaimInfo: {
                c.info("副本领奖", QString("%1倍领取 · %2体力").arg(int(a[0])).arg(int(a[1])));
                break;
            }
            case rust::WorkflowOp::ClickRewardButton: {
                c.state->staminaConfirmation = TaskState::StaminaConfirmation::Pending;
                lastRewardFrame = c.frameVersion;
                c.click(*button, a[0]);
                break;
            }
            case rust::WorkflowOp::GemStaminaDialog: {
                out[0] = bool(c.find("gem_add_stamina", {.horizontal = .4, .vertical = .05}));
                break;
            }
            case rust::WorkflowOp::PrepareReservePoint: {
                const auto exchange = matchingText(c.text(.16, .15, .48, .25, .7),
                    "^(?:兑换结晶波片|兌換結晶波片|Exchange\\s*Waveplates?)$");
                const auto replenish = exchange ? std::nullopt
                    : matchingText(c.text(.16, .15, .48, .25, .7),
                        "^(?:补充结晶波片|補充結晶波片|Replenish\\s*Waveplates?)$");
                if (!exchange && !replenish) {
                    if (a[0] == 0.) break;
                    const auto prompt = matchingText(c.text(.35, .84, .68, .96, .65),
                        "^(?:点击空白处继续|點擊空白處繼續|Click\\s+anywhere\\s+to\\s+continue)[.。…]*$");
                    if (!prompt) break;
                    const auto heading = c.text(.38, .19, .62, .32, .7);
                    const bool recognized = matchingText(heading, "^(?:获得|獲得|Obtained)$") ||
                        (matchingText(heading, "^荻得$") &&
                         matchingText(c.text(.46, .47, .56, .55, .65), "^[xX×]\\s*[1-9]\\d{0,3}$"));
                    if (recognized) {
                        point = prompt->box.center();
                        out[0] = 3.;
                    }
                    break;
                }
                auto confirm = matchingText(c.text(.54, .67, .81, .79, .7),
                    "^(?:确认|確認|Confirm)$");
                if (!confirm)
                    confirm = matchingText(c.text(.50, .58, .85, .72, .7),
                        "^(?:确认|確認|Confirm)$");
                if (!confirm) break;
                point = confirm->box.center();
                out[0] = exchange ? 1. : 2.;
                break;
            }
            case rust::WorkflowOp::ClickReservePoint: {
                c.click(point, a[0]);
                break;
            }
            case rust::WorkflowOp::Key: {
                c.key("esc", a[1]);
                break;
            }
            case rust::WorkflowOp::ReadRewardSpendEvidence: {
                if (c.frame.empty() || c.frameVersion == 0 || c.frameVersion == lastRewardFrame) break;
                lastRewardFrame = c.frameVersion;
                out[2] = true;
                const auto text = c.text(.2, .12, .8, .96, .7);
                // Continuous challenge displays its settlement page directly after the spend.
                const bool settlement =
                    matchingText(text, "^(?:挑战成功|挑戰成功|Challenge\\s*(?:Success|Complete|Completed))$") &&
                    matchingText(text, "^(?:退出副本|退出挑戰|退出挑战|Exit\\s*(?:Domain|Challenge|Instance))$") &&
                    matchingText(text, "^(?:重新挑战|重新挑戰|再次挑战|再次挑戰|Challenge\\s*Again|Retry\\s*Challenge)$");
                const bool receipt = settlement || rewardTextConfirmed(text) || (
                    matchingText(text, "^(?:获得奖励|獲得獎勵|获得物品|獲得物品|Rewards? Obtained|Items? Obtained)[.:：]*$") &&
                    matchingText(text, "^(?:离开|離開|退出|再次挑战|再次挑戰|重新挑战|重新挑戰|Leave|Exit|Challenge Again)$"));
                out[0] = receipt;
                const auto balances = receipt ? StaminaValues{} : staminaValues(c.text(.49, 0, .92, .1));
                out[1] = balances.total;
                break;
            }
            case rust::WorkflowOp::RewardSpendConfirmed:
                c.state->staminaConfirmation = TaskState::StaminaConfirmation::Confirmed;
                break;
            default:
                fail("Rust ClaimStamina 体力操作宿主无效");
            }
        });
    return {int(result[0]), result[1] != 0};
}
CubeBudget::CubeBudget(QString path, int limit, QDateTime now)
    : path_(std::move(path)), day_(now.addSecs(-4 * 3600).date().toString(Qt::ISODate)),
      limit_(cubeLimit(limit)) {
    data_ = read(false);
}
int CubeBudget::remaining() const {
    const std::array args{double(limit_), double(data_["reserved"].toInt())};
    return int(rust::workflowRun(rust::WorkflowMethod::CubeRemaining, args,
                                 [&](rust::WorkflowOp op, const double *a, double *out) {
                                     switch (op) {
                                     default:
                                         fail("Rust CubeRemaining 体力宿主操作无效");
                                     }
                                 })[0]);
}
QJsonObject CubeBudget::read(bool allowPending) const {
    QJsonObject fresh, data;
    const std::array args{double(allowPending)};
    rust::workflowRun(rust::WorkflowMethod::CubeRead, args,
                      [&](rust::WorkflowOp op, const double *a, double *out) {
                          switch (op) {
                          case rust::WorkflowOp::FreshCubeJournal: {
                              fresh = {{"day", day_}, {"reserved", 0}, {"verified", 0}, {"pending", false}};
                              break;
                          }
                          case rust::WorkflowOp::CubeFileExists: {
                              out[0] = QFile::exists(path_);
                              break;
                          }
                          case rust::WorkflowOp::UseFreshCubeJournal: {
                              data = fresh;
                              break;
                          }
                          case rust::WorkflowOp::ReadCubeJournal: {
                              data = readJson(path_);
                              break;
                          }
                          case rust::WorkflowOp::ValidateReserved: {
                              out[0] = integerValue(data, "reserved", int(a[0]));
                              break;
                          }
                          case rust::WorkflowOp::JournalPendingIsBool: {
                              out[0] = std::as_const(data)["pending"].isBool();
                              break;
                          }
                          case rust::WorkflowOp::JournalPending: {
                              out[0] = std::as_const(data)["pending"].toBool();
                              break;
                          }
                          case rust::WorkflowOp::JournalDayMatches: {
                              const auto stored = QDate::fromString(std::as_const(data)["day"].toString(), Qt::ISODate);
                              const auto today = QDate::fromString(day_, Qt::ISODate);
                              out[0] = stored == today;
                              out[1] = stored.isValid() && today.isValid() && stored < today;
                              out[2] = stored.isValid() && today.isValid() && stored > today;
                              break;
                          }
                          case rust::WorkflowOp::ValidateVerified: {
                              out[0] = integerValue(data, "verified", int(a[0]));
                              break;
                          }
                          case rust::WorkflowOp::JournalReserved: {
                              out[0] = std::as_const(data)["reserved"].toInt();
                              break;
                          }
                          case rust::WorkflowOp::Throw: {
                              cubeError(int(a[0]));
                              break;
                          }
                          default:
                              fail("Rust CubeRead 体力宿主操作无效");
                          }
                      });
    return data;
}
void CubeBudget::reserve() {
    std::optional<QLockFile> lock;
    rust::workflowRun(rust::WorkflowMethod::CubeReserve, {},
                      [&](rust::WorkflowOp op, const double *a, double *out) {
                          switch (op) {
                          case rust::WorkflowOp::CreateJournalDirectory: {
                              QDir().mkpath(QFileInfo(path_).absolutePath());
                              break;
                          }
                          case rust::WorkflowOp::LockCubeJournal: {
                              lock.emplace(path_ + ".lock");
                              out[0] = lock->tryLock(0);
                              break;
                          }
                          case rust::WorkflowOp::ReloadCubeState: {
                              data_ = read(a[0] != 0);
                              break;
                          }
                          case rust::WorkflowOp::CubePending: {
                              out[0] = pending();
                              break;
                          }
                          case rust::WorkflowOp::CubeRemaining: {
                              out[0] = remaining();
                              break;
                          }
                          case rust::WorkflowOp::CubeOwned: {
                              out[0] = owned_;
                              break;
                          }
                          case rust::WorkflowOp::CubeUsed: {
                              out[0] = used();
                              break;
                          }
                          case rust::WorkflowOp::SetCubeReserved: {
                              data_["reserved"] = int(a[0]);
                              break;
                          }
                          case rust::WorkflowOp::SetCubePending: {
                              data_["pending"] = a[0] != 0;
                              break;
                          }
                          case rust::WorkflowOp::WriteCubeJournal: {
                              writeJson(path_, data_);
                              break;
                          }
                          case rust::WorkflowOp::SetCubeOwned: {
                              owned_ = a[0] != 0;
                              break;
                          }
                          case rust::WorkflowOp::Throw: {
                              cubeError(int(a[0]));
                              break;
                          }
                          default:
                              fail("Rust CubeReserve 体力宿主操作无效");
                          }
                      });
}
void CubeBudget::verify() {
    std::optional<QLockFile> lock;
    QJsonObject current;
    rust::workflowRun(rust::WorkflowMethod::CubeVerify, {},
                      [&](rust::WorkflowOp op, const double *a, double *out) {
                          switch (op) {
                          case rust::WorkflowOp::CubeOwned: {
                              out[0] = owned_;
                              break;
                          }
                          case rust::WorkflowOp::LockCubeJournal: {
                              lock.emplace(path_ + ".lock");
                              out[0] = lock->tryLock(0);
                              break;
                          }
                          case rust::WorkflowOp::ReadCurrentCubeJournal: {
                              current = read(a[0] != 0);
                              break;
                          }
                          case rust::WorkflowOp::CurrentCubeStateMatches: {
                              out[0] = current == data_;
                              break;
                          }
                          case rust::WorkflowOp::CubePending: {
                              out[0] = pending();
                              break;
                          }
                          case rust::WorkflowOp::SetCubePending: {
                              data_["pending"] = a[0] != 0;
                              break;
                          }
                          case rust::WorkflowOp::CubeVerified: {
                              out[0] = std::as_const(data_)["verified"].toInt();
                              break;
                          }
                          case rust::WorkflowOp::SetCubeVerified: {
                              data_["verified"] = int(a[0]);
                              break;
                          }
                          case rust::WorkflowOp::WriteCubeJournal: {
                              writeJson(path_, data_);
                              break;
                          }
                          case rust::WorkflowOp::SetCubeOwned: {
                              owned_ = a[0] != 0;
                              break;
                          }
                          case rust::WorkflowOp::Throw: {
                              cubeError(int(a[0]));
                              break;
                          }
                          default:
                              fail("Rust CubeVerify 体力宿主操作无效");
                          }
                      });
}
void CubeBudget::release() {
    if (!owned_)
        fail("当前执行没有可核实的魔方操作");
    QLockFile lock(path_ + ".lock");
    if (!lock.tryLock(0))
        fail("体力魔方记录正在使用");
    const auto current = readJson(path_);
    const auto reservedValue = current["reserved"];
    const auto verifiedValue = current["verified"];
    const bool reservedOk = reservedValue.isDouble() && reservedValue.toInt() >= 1 &&
                            reservedValue.toInt() <= limit_;
    const bool verifiedOk = verifiedValue.isDouble() && verifiedValue.toInt() >= 0 &&
                            verifiedValue.toInt() <= reservedValue.toInt();
    if (current["day"].toString() != day_ || !current["pending"].toBool() || !reservedOk ||
        !verifiedOk || current != data_)
        fail("魔方操作记录已变化，需要核对");
    data_ = current;
    data_["reserved"] = reservedValue.toInt() - 1;
    data_["pending"] = false;
    writeJson(path_, data_);
    owned_ = false;
}
bool useOneDailyCube(TaskContext &c, CubeBudget &budget, bool consume) {
    StaminaValues before, after;
    QVector<Counter> entries;
    QVector<TextLine> descriptions, counts;
    QJsonArray inventoryBefore;
    QString description;
    std::optional<TextLine> cancel, confirm;
    const std::array args{double(consume)};
    return rust::workflowRun(
               rust::WorkflowMethod::UseDailyCube, args,
               [&](rust::WorkflowOp op, const double *a, double *out) {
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
                   case rust::WorkflowOp::Refresh: {
                       c.refresh();
                       break;
                   }
                   case rust::WorkflowOp::InvalidCondition: {
                       fail("等待条件参数无效");
                       break;
                   }
                   case rust::WorkflowOp::Sleep: {
                       c.sleep(a[0]);
                       break;
                   }
                   case rust::WorkflowOp::HasInfo: {
                       out[0] = bool(c.info);
                       break;
                   }
                   case rust::WorkflowOp::Throw: {
                       const int reason = int(a[0]);
                       if (c.diagnostic && reason >= 412 && reason <= 414) {
                           QJsonArray inventory;
                           for (const auto &line : counts) inventory.append(line.json());
                           c.diagnostic("体力魔方补充结果待核对",
                                        {{"reason", reason}, {"before", QJsonArray{before.current, before.reserve}},
                                         {"after", QJsonArray{after.current, after.reserve}},
                                         {"inventory_before_ocr", inventoryBefore}, {"inventory_after_ocr", inventory},
                                         {"journal_pending", budget.pending()}});
                       }
                       cubeError(reason);
                       break;
                   }
                   case rust::WorkflowOp::ReadBeforeStamina: {
                       before = readStamina(c);
                       out[0] = before.current;
                       out[1] = before.reserve;
                       out[2] = before.total;
                       break;
                   }
                   case rust::WorkflowOp::BudgetRemaining: {
                       out[0] = budget.remaining();
                       break;
                   }
                   case rust::WorkflowOp::BudgetPending: {
                       out[0] = budget.pending();
                       break;
                   }
                   case rust::WorkflowOp::CubeDialog: {
                       out[0] = bool(matchingText(c.text(.18, .17, .4, .23),
                                                  "补充结晶波片|補充結晶波片|replenish waveplates"));
                       break;
                   }
                   case rust::WorkflowOp::ReadCubeOpenCounters: {
                       entries = counters(c.text(.49, 0, .92, .1));
                       out[0] = double(entries.size());
                       break;
                   }
                   case rust::WorkflowOp::CounterMaximum: {
                       out[0] = entries.at(int(a[0])).maximum;
                       break;
                   }
                   case rust::WorkflowOp::CubeOpenCounterBox: {
                       const auto &b = entries.at(int(a[0])).line.box;
                       out[0] = b.x();
                       out[1] = b.width();
                       break;
                   }
                   case rust::WorkflowOp::ImageSize: {
                       out[0] = c.frame.cols;
                       out[1] = c.frame.rows;
                       break;
                   }
                   case rust::WorkflowOp::PixelRound: {
                       out[0] = pixelRound(a[0]);
                       break;
                   }
                   case rust::WorkflowOp::ClickCubeCounterPoint: {
                       c.click(QPointF(a[0], a[1]), a[2]);
                       break;
                   }
                   case rust::WorkflowOp::ClickRelative: {
                       c.clickRelative(a[0], a[1], a[2]);
                       break;
                   }
                   case rust::WorkflowOp::ReadCubeStockDescription: {
                       descriptions = c.text(.37, .53, .63, .585);
                       description.clear();
                       out[0] = double(descriptions.size());
                       break;
                   }
                   case rust::WorkflowOp::AppendCubeStockDescription: {
                       description += QString(descriptions.at(int(a[0])).text).remove(' ');
                       break;
                   }
                   case rust::WorkflowOp::CubeStockDescriptionValid: {
                       const QRegularExpression one("消耗1[结結]晶[溶熔][剂劑][补補]充60[结結]晶波片|"
                                                    "consume1crystalsolvent.*60waveplates",
                                                    QRegularExpression::CaseInsensitiveOption);
                       out[0] = one.match(description).hasMatch();
                       break;
                   }
                   case rust::WorkflowOp::ReadCubeStockCounts: {
                       counts = c.textScaled(gameBox(c.frame, .50, .49, .535, .53));
                       out[0] = double(counts.size());
                       break;
                   }
                   case rust::WorkflowOp::CubeStockCountMatches: {
                       out[0] =
                           QRegularExpression("^\\d+$").match(counts.at(int(a[0])).text.trimmed()).hasMatch();
                       break;
                   }
                   case rust::WorkflowOp::CubeStockCountValue: {
                       bool ok = false;
                       out[0] = counts.at(int(a[0])).text.trimmed().toInt(&ok);
                       out[1] = ok;
                       break;
                   }
                   case rust::WorkflowOp::FindCubeCancel: {
                       cancel = matchingText(c.text(.22, .68, .4, .76), "^(?:取消|cancel)$");
                       out[0] = cancel.has_value();
                       break;
                   }
                   case rust::WorkflowOp::ClickCubeCancel: {
                       c.click(*cancel, a[0]);
                       break;
                   }
                   case rust::WorkflowOp::FindCubeConfirm: {
                       confirm = matchingText(c.text(.60, .68, .79, .76), "^(?:确认|確認|confirm)$");
                       out[0] = confirm.has_value();
                       break;
                   }
                   case rust::WorkflowOp::CubeCheckInfo: {
                       c.info("体力魔方检查", QString("库存 %1；单次补充 60 体力；未消耗").arg(int(a[0])));
                       break;
                   }
                   case rust::WorkflowOp::ReserveCubeBudget: {
                       budget.reserve();
                       break;
                   }
                   case rust::WorkflowOp::ClickCubeConfirm: {
                       for (const auto &line : counts) inventoryBefore.append(line.json());
                       counts.clear();
                       c.state->staminaConfirmation = TaskState::StaminaConfirmation::Pending;
                       c.click(*confirm, a[0]);
                       break;
                   }
                   case rust::WorkflowOp::ReadAfterStamina: {
                       after = readStamina(c);
                       if (after.current < 0) {
                           const auto prompt = matchingText(
                               c.text(.35, .72, .68, .86, .65),
                               "(?:点击空白处继续|點擊空白處繼續|Click\\s+anywhere\\s+to\\s+continue)");
                           if (prompt) {
                               c.clickRelative(.5, .78, .3);
                               c.refresh();
                               after = readStamina(c);
                           }
                       }
                       out[0] = after.current;
                       out[1] = after.reserve;
                       out[2] = after.total;
                       break;
                   }
                   case rust::WorkflowOp::VerifyCubeBudget: {
                       budget.verify();
                       c.state->staminaConfirmation = TaskState::StaminaConfirmation::Confirmed;
                       break;
                   }
                   case rust::WorkflowOp::CubeUsedInfo: {
                       c.info("今日体力魔方", QString("%1/%2").arg(budget.used()).arg(budget.limit()));
                       break;
                   }
                   case rust::WorkflowOp::ReleaseCubeBudget: {
                       budget.release();
                       c.state->staminaConfirmation = TaskState::StaminaConfirmation::Ready;
                       break;
                   }
                   case rust::WorkflowOp::CubeNoConsumptionInfo: {
                       c.info("今日体力魔方",
                              QString("未消耗，已恢复今日次数 %1/%2").arg(budget.used()).arg(budget.limit()));
                       break;
                   }
                   default:
                       fail("Rust UseDailyCube 体力操作宿主无效");
                   }
               })[0] != 0;
}
} // namespace okww::runtime
