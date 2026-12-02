use crate::services::*;
impl Host {
    fn run_echo_round_combat(&self) -> Result {
        if self.flag(Op::RunEchoCombatOnce, &[])? {
            self.action(Op::RestartEchoDomain, &[])?;
            if self.flag(Op::RunEchoCombatOnce, &[])? {
                return self.action(Op::EchoCombatFailure, &[3.]);
            }
        }
        Ok(())
    }
    fn verify_echo_domain_round(&self) -> Result {
        // Target loss is possible with a clean capture card feed too. Rejoin
        // only while the boss is confirmed alive; actual restarts stay capped.
        let max_recoveries = 6;
        let mut restarts = 0;
        for retry in 0..=max_recoveries {
            let outcome = Cell::new(self.scalar(Op::EchoDomainRoundOutcome, &[])?);
            if outcome.get() == 0. && !self.wait_for_interval(
                || {
                    let value = self.scalar(Op::EchoDomainRoundOutcome, &[])?;
                    outcome.set(value);
                    Ok(value != 0.)
                },
                12.,
                0.35,
            )? {
                return self.action(Op::EchoCombatFailure, &[2.]);
            }
            if outcome.get() == 1. {
                return Ok(());
            }
            let failed = outcome.get() == -1.;
            if retry == max_recoveries || (failed && restarts == 2) {
                return self.action(Op::EchoCombatFailure, &[2.]);
            }
            if failed {
                restarts += 1;
            }
            if self.flag(Op::HasInfo, &[])? {
                self.action(
                    Op::EchoDomainRoundRecoveryInfo,
                    &[outcome.get(), retry as f64 + 1., max_recoveries as f64],
                )?;
            }
            if failed {
                self.action(Op::RestartEchoDomain, &[])?;
            }
            self.run_echo_round_combat()?;
        }
        Err(HOST_ERROR)
    }
    pub(in crate::services) fn run_echo_combat(
        &self,
        method: Method,
        _a: &[f64],
    ) -> Result<[f64; 3]> {
        match method {
            Method::EchoInteractions => self.echo_interactions()?,
            Method::EchoSingle => return Ok([self.echo_single()? as f64, 0., 0.]),
            _ => return Err(INVALID_ACTION),
        }
        Ok([0.; 3])
    }
    fn echo_single(&self) -> Result<i32> {
        let material = self.flag(Op::EchoEnhanced, &[])? && self.flag(Op::EchoMaterialMode, &[])?;
        let mut total = self.scalar(Op::EchoRepeatCount, &[])? as i32;
        if material {
            if !self.flag(Op::EchoWeeklyCategory, &[])? {
                return Ok(0);
            }
            total = self.scalar(Op::ReadEchoWeeklyMaterialCount, &[])? as i32;
        }
        if total <= 0 {
            return Ok(0);
        }
        if total > 10_000_000 {
            self.action(Op::EchoCombatFailure, &[0.])?;
        }
        self.action(Op::ReadEchoRealm, &[])?;
        self.action(Op::ApplyEchoParameters, &[])?;
        let now = self.scalar(Op::Now, &[])?;
        self.action(Op::StoreEchoStartedAt, &[now])?;
        self.action(Op::StoreEchoTreasure, &[0.])?;
        self.action(Op::StoreEchoEntryAtHeal, &[0.])?;
        if self.flag(Op::EchoTeleportEnabled, &[])? {
            self.action(Op::TeleportEcho, &[])?;
        }
        let mut count = 0;
        let mut recoveries = 0;
        let mut travel_retries = 0;
        let mut restart_required = false;
        while count < total {
            let round = (|| -> Result {
                self.action(Op::CheckEchoRealm, &[60.])?;
                if restart_required {
                    self.action(Op::RestartEchoDomain, &[])?;
                    restart_required = false;
                } else {
                    self.prepare_echo_round()?;
                    if !self.flag(Op::EchoRealm, &[])?
                        && !self.flag(Op::EchoTreasure, &[])?
                        && !self.flag(Op::EchoCombat, &[])?
                    {
                        if !self.flag(Op::FollowEchoBossDefault, &[])? {
                            self.action(Op::FindEchoNearestBoss, &[])?;
                            self.action(Op::Sleep, &[0.5])?;
                            self.action(Op::SeekEchoCombat, &[12., 1., 1.])?;
                        }
                        self.action(Op::HuntEchoTreasure, &[])?;
                    }
                }
                let wait = self.scalar(Op::EchoCombatWait, &[])?;
                self.action(Op::Sleep, &[wait])?;
                self.action(Op::RecognizeEchoBoss, &[])?;
                self.action(Op::CreateEchoCombatOptions, &[])?;
                self.action(Op::SetEchoCombatWait, &[20.])?;
                self.action(Op::SetEchoCombatRequired, &[1.])?;
                let liberation = self.flag(Op::EchoUseLiberation, &[])?;
                self.action(Op::SetEchoCombatLiberation, &[liberation as u8 as f64])?;
                self.action(Op::SetEchoCombatRecovery, &[])?;
                let expect_domain_result = self.flag(Op::ExpectEchoDomainOutcome, &[])?;
                self.run_echo_round_combat()?;
                let domain_round = expect_domain_result || self.flag(Op::ExpectEchoDomainOutcome, &[])?;
                if domain_round {
                    self.verify_echo_domain_round()?;
                }
                let mut dropped = self.flag(Op::EchoPickEchoOnly, &[])?;
                if !dropped {
                    // Victory is already confirmed. Searching for the drop
                    // must not start a new combat session inside this round.
                    let check_combat = (!domain_round) as u8 as f64;
                    match self.scalar(Op::EchoPickupMethod, &[])? as i32 {
                        0 => {
                            let turn = self.flag(Op::EchoRealm, &[])?;
                            let timeout = if self.flag(Op::EchoRealm, &[])? {
                                12.
                            } else {
                                4.
                            };
                            let threshold = if self.flag(Op::EchoRealm, &[])? {
                                0.25
                            } else {
                                0.65
                            };
                            dropped = self.flag(
                                Op::FindEchoDrop,
                                &[turn as u8 as f64, timeout, threshold, check_combat],
                            )?;
                        }
                        1 => dropped = self.flag(Op::CircleEchoDrop, &[2.])?,
                        _ => {
                            dropped = self.flag(Op::WalkEchoDrop, &[check_combat])?
                                && self.flag(Op::EchoPickEchoOnly, &[])?
                        }
                    }
                }
                if dropped {
                    self.action(Op::IncrementEchoDrops, &[])?;
                }
                if self.flag(Op::HasInfo, &[])? {
                    self.action(Op::EchoRoundPickupResult, &[dropped as u8 as f64])?;
                }
                if material {
                    let mut confirmed = false;
                    for _ in 0..2 {
                        if confirmed {
                            break;
                        }
                        self.action(Op::WalkEchoMaterialTreasure, &[])?;
                        self.action(Op::PickEchoMaterialTreasure, &[])?;
                        self.action(Op::Sleep, &[1.])?;
                        if self.wait_for(|| self.flag(Op::ReadEchoMaterialClaim, &[]), 3.)? {
                            self.action(Op::Sleep, &[0.5])?;
                            let [x, width, y] = self.call(Op::EchoMaterialClaimPoint, &[])?;
                            self.action(Op::ClickEchoMaterialPoint, &[x - width, y])?;
                            confirmed = true;
                        }
                    }
                    if !confirmed {
                        self.action(Op::EchoCombatFailure, &[1.])?;
                    }
                    self.action(Op::WaitEchoMaterialReward, &[])?;
                    self.action(Op::Sleep, &[4.])?;
                    let x = if self.flag(Op::EchoRealm, &[])? {
                        if count + 1 < total {
                            0.63
                        } else {
                            0.37
                        }
                    } else {
                        0.5
                    };
                    if count + 1 < total && x == 0.63 && self.flag(Op::RemoteEchoRun, &[])? {
                        // The reward is already verified. If reopening fails,
                        // recovery must start the next round, not claim again.
                        count += 1;
                        self.action(Op::IncrementEchoTotalCompleted, &[])?;
                        self.action(Op::RestartEchoDomain, &[])?;
                        self.action(Op::StoreEchoJustEntered, &[1.])?;
                        travel_retries = 0;
                        recoveries = 0;
                        if self.flag(Op::HasInfo, &[])? {
                            self.action(Op::EchoSingleCountsInfo, &[count as f64, total as f64])?;
                        }
                        return Ok(());
                    } else {
                        self.action(Op::ClickRelative, &[x, 0.85, 1.])?;
                        self.action(Op::EchoWaitTeam, &[120.])?;
                    }
                    if self.flag(Op::EchoRealm, &[])? && count + 1 < total {
                        self.action(Op::StoreEchoJustEntered, &[1.])?;
                    }
                }
                count += 1;
                self.action(Op::IncrementEchoTotalCompleted, &[])?;
                restart_required = domain_round && !material && count < total;
                if self.flag(Op::EchoEnhanced, &[])? {
                    recoveries = 0;
                }
                travel_retries = 0;
                if self.flag(Op::HasInfo, &[])? {
                    self.action(Op::EchoSingleCountsInfo, &[count as f64, total as f64])?;
                }
                // A confirmed instance round either restarts explicitly or exits.
                // Probing combat on its reward screen can rearm the old encounter.
                if (!domain_round || (material && count < total))
                    && !self.flag(Op::EchoBypassWait, &[])?
                {
                    let timeout = if dropped && !self.flag(Op::EchoTreasure, &[])? {
                        5.
                    } else {
                        1.
                    };
                    self.wait_for(|| self.flag(Op::EchoCombat, &[]), timeout)?;
                }
                Ok(())
            })();
            if round.is_ok() {
                continue;
            }
            match self.scalar(Op::ExceptionKind, &[])? as i32 {
                3 => {
                    self.action(Op::ClearException, &[])?;
                    if !self.flag(Op::EchoTeleportEnabled, &[])? {
                        self.action(Op::RethrowHandled, &[])?;
                        return Err(HOST_ERROR);
                    }
                    recoveries += 1;
                    let limit = if self.flag(Op::EchoEnhanced, &[])? {
                        3
                    } else {
                        2
                    };
                    if recoveries > limit {
                        self.action(Op::RethrowHandled, &[])?;
                        return Err(HOST_ERROR);
                    }
                    self.action(Op::StoreEchoEntryAtHeal, &[1.])?;
                    self.action(Op::TeleportEcho, &[])?;
                    restart_required = false;
                }
                9 => {
                    self.action(Op::ClearException, &[])?;
                    if travel_retries >= 2
                        || !self.flag(Op::RemoteEchoRun, &[])?
                        || !self.flag(Op::EchoTeleportEnabled, &[])?
                    {
                        self.action(Op::RethrowHandled, &[])?;
                        return Err(HOST_ERROR);
                    }
                    travel_retries += 1;
                    self.action(Op::TeleportEcho, &[])?;
                    restart_required = false;
                }
                2 => {
                    self.action(Op::ClearException, &[])?;
                    if !self.flag(Op::EchoTeleportEnabled, &[])?
                        || !self.flag(Op::EchoWalkResultCombat, &[])?
                    {
                        self.action(Op::RethrowHandled, &[])?;
                        return Err(HOST_ERROR);
                    }
                    travel_retries += 1;
                    if travel_retries > 3 {
                        self.action(Op::RethrowHandled, &[])?;
                        return Err(HOST_ERROR);
                    }
                    self.action(Op::TeleportEcho, &[])?;
                    restart_required = false;
                }
                _ => return Err(HOST_ERROR),
            }
        }
        if material {
            self.action(Op::NavEnsureMain, &[120.])?;
        }
        Ok(count)
    }
    fn prepare_echo_round(&self) -> Result {
        self.action(Op::RunEchoInteractions, &[])?;
        if self.flag(Op::EchoJustEntered, &[])? {
            return self.action(Op::StoreEchoJustEntered, &[0.]);
        }
        if self.flag(Op::EchoCombat, &[])? {
            return Ok(());
        }
        if self.flag(Op::EchoRealm, &[])? && !self.flag(Op::EchoInWorld, &[])? {
            self.action(Op::RestartEchoDomain, &[])?;
            return self.action(Op::Sleep, &[0.1]);
        }
        if self.flag(Op::EchoTreasure, &[])? {
            self.wait_for(
                || {
                    Ok(self.flag(Op::EchoTreasureFound, &[])?
                        || self.flag(Op::EchoCombat, &[])?
                        || self.flag(Op::EchoHasInteract, &[])?)
                },
                5.,
            )?;
        }
        if self.flag(Op::EchoCombat, &[])? {
            return Ok(());
        }
        if self.flag(Op::EchoTreasureRestart, &[])? {
            self.action(Op::StoreEchoTreasure, &[1.])?;
            if self.flag(Op::EchoTeleportEnabled, &[])? && self.flag(Op::EchoRealm, &[])? {
                return self.action(Op::EnterEchoFromF, &[]);
            }
        }
        self.action(Op::ScrollEchoInteractions, &[])
    }
    fn echo_interactions(&self) -> Result {
        if self.flag(Op::DesktopCapture, &[])? && self.flag(Op::EchoJustEntered, &[])? {
            return Ok(());
        }
        if self.flag(Op::EchoCombat, &[])? {
            return Ok(());
        }
        let boss = self.scalar(Op::EchoInteractionBoss, &[])? as i32;
        if boss == 4 && self.scalar(Op::Now, &[])? - self.scalar(Op::EchoLastNight, &[])? > 660. {
            self.action(Op::ChangeEchoNight, &[])?;
        }
        match boss {
            0 => {
                if !self.flag(Op::EchoHasInteract, &[])? {
                    self.action(Op::FindEchoNearestBoss, &[])?;
                    self.action(Op::EchoTapKey, &[3., 0.5, 0.25])?;
                    self.action(Op::EchoTapKey, &[0., 0.5, 0.02])?;
                }
                if self.flag(Op::WalkEchoFallacyInteract, &[])? {
                    self.action(Op::ScrollEchoInteractions, &[])?;
                }
                self.action(Op::SeekEchoCombat, &[300., 0., 0.])?;
            }
            1 => {
                let mut index = 0;
                // The original for-condition probes F before testing the limit.
                while self.flag(Op::EchoHasInteract, &[])? && index < 20 {
                    self.action(Op::Sleep, &[1.])?;
                    if self.flag(Op::EchoPickEchoOnly, &[])? {
                        self.action(Op::IncrementEchoDrops, &[])?;
                    }
                    index += 1;
                }
                let travel = (|| {
                    self.action(Op::FindEchoNearestBoss, &[])?;
                    self.action(Op::Sleep, &[2.])
                })();
                if travel.is_err() {
                    if self.scalar(Op::ExceptionKind, &[])? != 2. {
                        return Err(HOST_ERROR);
                    }
                    self.action(Op::ClearException, &[])?;
                    self.action(Op::EnsureEchoMainDefault, &[])?;
                }
                self.action(Op::SeekEchoCombat, &[5., 1., 0.])?;
                self.action(Op::HuntEchoTreasure, &[])?;
                self.action(Op::SeekEchoCombat, &[300., 0., 0.])?;
            }
            2 => {
                self.action(Op::StoreEchoRealm, &[1.])?;
                if !self.flag(Op::EchoInWorld, &[])? {
                    self.action(Op::ExitEchoRealm, &[120.])?;
                    self.action(Op::Sleep, &[2.])?;
                }
                if self.flag(Op::EchoInWorld, &[])? {
                    self.action(Op::EchoPickDefault, &[])?;
                    self.action(Op::Sleep, &[2.])?;
                    self.action(Op::EchoWaitTeam, &[120.])?;
                    self.action(Op::Sleep, &[2.])?;
                    self.action(Op::SeekEchoCombat, &[10., 0., 0.])?;
                }
            }
            3 => {
                if self.flag(Op::EchoTreasureFound, &[])? || self.flag(Op::EchoHasInteract, &[])? {
                    if self.flag(Op::EchoTreasureRestart, &[])? {
                        self.action(Op::StoreEchoTreasure, &[1.])?;
                    }
                    self.action(Op::ScrollEchoInteractions, &[])?;
                }
                self.action(Op::Sleep, &[1.])?;
                if !self.flag(Op::EchoCombat, &[])? {
                    if !self.flag(Op::EchoTreasure, &[])? {
                        self.action(Op::FindEchoNearestBoss, &[])?;
                        self.action(Op::SeekEchoCombat, &[12., 1., 1.])?;
                    } else if !self.flag(Op::SeekEchoCombat, &[8., 1., 1.])? {
                        self.action(Op::FollowEchoBossMinimap, &[10.])?;
                    }
                    self.action(Op::HuntEchoTreasure, &[])?;
                }
                self.action(Op::SeekEchoCombat, &[10., 0., 0.])?;
            }
            _ => {}
        }
        Ok(())
    }
}
