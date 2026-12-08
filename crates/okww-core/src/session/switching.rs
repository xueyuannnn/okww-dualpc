use super::*;
impl Host {
    fn choose_next(&self, intro: bool, low_con: bool) -> SessionResult<bool> {
        self.action(Op::ClearCandidates, &[])?;
        let count = self.call(Op::PartySize, &[])? as usize;
        for index in 0..count {
            let args = [index as f64, intro as u8 as f64, low_con as u8 as f64];
            let overridden = if self.flag(Op::PythonMacro, &[])? {
                self.values(Op::PythonPriority, &args)?
            } else if self.flag(Op::MacroExists, &[])? {
                self.values(Op::NativeMacroPriority, &args)?
            } else {
                [0.; 3]
            };
            let priority = if overridden[0] != 0. {
                overridden[1]
            } else {
                self.call(Op::BuiltinPriority, &args)?
            };
            self.action(Op::AppendCandidate, &[index as f64, priority])?;
        }
        let index = self.call(Op::ChooseDecision, &[intro as u8 as f64])?;
        self.action(Op::LogSwitch, &[])?;
        let same = self.flag(Op::DecisionMatchesPrevious, &[])?;
        self.action(Op::DisposeCandidates, &[])?;
        if same {
            self.action(Op::ClearTarget, &[])?;
            return Ok(false);
        }
        self.action(Op::SetTarget, &[index])?;
        Ok(true)
    }
    pub(super) fn switch_next(&self, free_intro: bool, low_con: bool) -> SessionResult {
        self.action(Op::UpdatePortraits, &[])?;
        let mut intro = free_intro;
        if !intro {
            let mut concerto = self.call(Op::PreviousCon, &[])?;
            if concerto > 0.8 && concerto != 1. {
                self.action(Op::Sleep, &[0.05])?;
                self.action(Op::NextFrame, &[])?;
                concerto = self.call(Op::PreviousCon, &[])?;
            }
            intro = concerto == 1.;
        }
        if !self.choose_next(intro, low_con)? {
            return self.action(Op::PreviousNormalAttack, &[0.2]);
        }
        self.action(Op::ApplyIntro, &[intro as u8 as f64])?;
        let start = self.now()?;
        let mut last_click = 0.;
        let remote = self.flag(Op::DesktopCapture, &[])?
            && self.flag(Op::StreamedImage, &[])?
            && !self.flag(Op::LocalDesktopGame, &[])?;
        let typed = self.observe.is_some();
        let mut first_target_frame = None;
        let mut first_previous_frame = None;
        let mut sent_frame = None;
        let (mut stable_other, mut stable_other_frame) = (-1, 0);
        while self.now()? - start <= 10. {
            if !self.flag(Op::TargetSkipCheck, &[intro as u8 as f64])? {
                self.action(Op::CheckCombat, &[])?;
            } else {
                self.action(Op::Watchdog, &[])?;
            }
            let party = self.observed_party()?;
            let hud = [f64::from(u8::from(party.hud == BattleObservation::PRESENT)),
                f64::from(party.party_size), f64::from(party.current)];
            if (!typed || sent_frame.is_none()) && self.flag(Op::TargetDowned, &[])? {
                if !self.choose_next(intro, low_con)? {
                    return self.action(Op::PreviousNormalAttack, &[0.2]);
                }
                first_target_frame = None;
                first_previous_frame = None;
                sent_frame = None;
                self.action(Op::ApplyIntro, &[intro as u8 as f64])?;
                self.action(Op::NextFrame, &[])?;
                continue;
            }
            let mut target_confirmed = false;
            if remote || typed {
                let target = self.call(Op::TargetIndex, &[])?;
                if hud[0] == 0. || hud[1] != self.call(Op::PartySize, &[])? || hud[2] < 0. {
                    first_target_frame = None;
                    first_previous_frame = None;
                    stable_other = -1;
                    self.action(Op::Sleep, &[0.025])?;
                    self.action(Op::NextFrame, &[])?;
                    continue;
                }
                if hud[2] == target {
                    first_previous_frame = None;
                    let frame = if typed { party.sequence } else { self.call(Op::SwitchFrameSequence, &[])? as u64 };
                    target_confirmed = if typed {
                        switch_evidence(sent_frame.unwrap_or(0), first_target_frame.unwrap_or(0), frame) == 2
                    } else {
                        first_target_frame.is_some_and(|first| frame != first)
                    };
                    if !target_confirmed {
                        if !typed || frame > sent_frame.unwrap_or(0) {
                            first_target_frame.get_or_insert(frame);
                        }
                        self.action(Op::Sleep, &[0.025])?;
                        self.action(Op::NextFrame, &[])?;
                        continue;
                    }
                } else {
                    first_target_frame = None;
                }
            }
            let old = self.call(Op::PreviousIndex, &[])?;
            if typed && !target_confirmed && hud[2] != old {
                first_previous_frame = None;
                // Two distinct frames showing a different actor invalidate this switch attempt.
                if stable_other == party.current && party.sequence > stable_other_frame {
                    self.flag(Op::LoadParty, &[0.])?;
                    return Ok(());
                }
                stable_other = party.current;
                stable_other_frame = party.sequence;
                self.action(Op::Sleep, &[0.025])?;
                self.action(Op::NextFrame, &[])?;
                continue;
            }
            stable_other = -1;
            if let Some(sent) = sent_frame.filter(|_| typed && !target_confirmed) {
                let state = switch_evidence(sent, first_previous_frame.unwrap_or(0), party.sequence);
                if state == 1 {
                    first_previous_frame.get_or_insert(party.sequence);
                }
                if state != 2 || self.now()? - last_click < 0.45 {
                    self.action(Op::Sleep, &[0.025])?;
                    self.action(Op::NextFrame, &[])?;
                    continue;
                }
                if self.flag(Op::TargetDowned, &[])? {
                    self.flag(Op::LoadParty, &[0.])?;
                    return Ok(());
                }
            }
            if hud[2] == old && (!typed || sent_frame.is_none()) {
                self.action(Op::UpdatePortraits, &[])?;
                let refreshed = intro || self.flag(Op::PreviousConFull, &[])?;
                if refreshed != intro {
                    intro = refreshed;
                    if !self.choose_next(intro, low_con)? {
                        return self.action(Op::PreviousNormalAttack, &[0.2]);
                    }
                }
                self.action(Op::ApplyIntro, &[intro as u8 as f64])?;
                if intro && self.flag(Op::PreviousCheckF, &[])? {
                    self.action(Op::BreakF, &[])?;
                }
            }
            if !target_confirmed && self.flag(Op::TargetWaitSwitch, &[])? {
                self.action(Op::ClickDefault, &[])?;
                self.action(Op::Sleep, &[0.1])?;
                continue;
            }
            if !target_confirmed && self.now()? - last_click > if typed { 0.35 } else if remote { 0.25 } else { 0.1 } {
                last_click = self.now()?;
                if typed {
                    sent_frame = Some(party.sequence);
                    first_previous_frame = None;
                }
                self.action(Op::TapTargetIndex, &[if remote || typed { 0.05 } else { 0.01 }])?;
                if !remote && !typed {
                    self.action(Op::Sleep, &[0.001])?;
                    self.action(Op::ClickDefault, &[])?;
                    self.action(Op::Sleep, &[0.001])?;
                }
            }
            if (remote || typed) && !target_confirmed {
                self.action(Op::Sleep, &[0.025])?;
                self.action(Op::NextFrame, &[])?;
                continue;
            }
            let hud = if typed { hud } else { self.values(Op::ReadHud, &[])? };
            if hud[0] == 0. {
                if self.flag(Op::StreamedImage, &[])? && self.flag(Op::WaitCurrentRestore, &[1.])? {
                    continue;
                }
                self.action(Op::Watchdog, &[])?;
                return self.fail(14.);
            }
            if hud[2] == self.call(Op::TargetIndex, &[])? {
                self.set_bool(Bool::InLiberation, false)?;
                if !intro && self.flag(Op::PreviousCheckF, &[])? {
                    self.action(Op::BreakF, &[])?;
                }
                self.action(Op::PreviousSwitchOut, &[intro as u8 as f64])?;
                self.action(Op::SetTargetCurrent, &[])?;
                self.action(Op::SetTargetSwitchIn, &[self.now()?])?;
                if intro {
                    self.action(Op::FreezeSwitchIntro, &[])?;
                    self.action(Op::SetPreviousOutro, &[self.now()?])?;
                }
                if self.flag(Op::HasSwitchPost, &[])? {
                    self.action(Op::RunSwitchPost, &[intro as u8 as f64])?;
                }
                self.action(Op::PublishParty, &[])?;
                return Ok(());
            }
            self.action(Op::NextFrame, &[])?;
        }
        if typed && self.flag(Op::LoadParty, &[0.])? {
            return Ok(());
        }
        self.fail(13.)
    }
}

pub(crate) fn switch_evidence(sent: u64, first: u64, latest: u64) -> u8 {
    if latest == 0 || latest <= sent {
        0
    } else if first > sent && latest > first {
        2
    } else {
        1
    }
}

#[cfg(test)]
#[test]
fn switch_requires_distinct_frames_after_input() {
    let sent = (1_u64 << 57) + 3;
    assert_eq!(switch_evidence(sent, 0, sent), 0);
    assert_eq!(switch_evidence(sent, 0, sent + 1), 1);
    assert_eq!(switch_evidence(sent, sent + 1, sent + 1), 1);
    assert_eq!(switch_evidence(sent, sent + 1, sent + 2), 2);
}
