use crate::services::*;
impl Host {
    fn read_accounts(&self) -> Result {
        self.action(Op::ReadAccountText, &[])?;
        let count = self.scalar(Op::AccountTextCount, &[])? as usize;
        for index in 0..count {
            if self.flag(Op::AccountTextMatches, &[index as f64])? {
                self.action(Op::AppendAccountText, &[index as f64])?;
            }
        }
        self.action(Op::SortAccountText, &[])
    }
    fn current_account(&self) -> Result {
        if !self.wait_for_interval(
            || {
                self.action(Op::ReadAccounts, &[])?;
                Ok(self.scalar(Op::AccountLineCount, &[])? == 1.)
            },
            60.,
            0.4,
        )? {
            self.action(Op::AccountFailure, &[1.])?;
        }
        self.action(Op::SelectFirstAccountLine, &[])
    }
    fn logout_account(&self) -> Result {
        self.action(Op::NavEnsureMain, &[100.])?;
        self.action(Op::AccountEscape, &[1.5])?;
        if !self.wait_for(|| self.flag(Op::AccountSettingsFound, &[]), 10.)? {
            self.action(Op::AccountFailure, &[2.])?;
        }
        self.action(Op::ClickRelative, &[0.04, 0.96, 1.])?;
        self.action(Op::ConfirmAccountLogout, &[])?;
        self.action(Op::ResetAccountLoggedIn, &[])?;
        self.action(Op::ReadCurrentAccount, &[])
    }
    fn choose_account(&self, apply_selection: bool) -> Result {
        self.action(Op::ReadCurrentAccount, &[])?;
        self.action(Op::ClickAccountLine, &[0.8])?;
        let pages = (self.scalar(Op::AccountPageLimit, &[])? as i32).clamp(1, 40);
        for _ in 0..pages {
            self.action(Op::ReadAccounts, &[])?;
            if self.scalar(Op::AccountLineCount, &[])? == 0. {
                self.action(Op::AccountFailure, &[3.])?;
            }
            self.action(Op::ReadNextAccount, &[])?;
            if !apply_selection || self.flag(Op::HasSelectedAccount, &[])? {
                break;
            }
            self.action(Op::ClearAccountNames, &[])?;
            let count = self.scalar(Op::AccountLineCount, &[])? as usize;
            for index in 0..count {
                self.action(Op::AppendNormalizedAccountName, &[index as f64])?;
            }
            self.action(Op::JoinAccountNames, &[])?;
            if self.flag(Op::AccountFingerprintUnchanged, &[])? {
                self.action(Op::AccountEscape, &[0.3])?;
                self.action(Op::ClearSelectedAccount, &[])?;
                return Ok(());
            }
            self.action(Op::StoreAccountFingerprint, &[])?;
            self.action(Op::ScrollAccountList, &[])?;
            self.action(Op::Sleep, &[0.5])?;
        }
        if !apply_selection {
            if self.flag(Op::HasSelectedAccount, &[])? {
                self.action(Op::ClickAccountLine, &[0.5])?;
            } else {
                self.action(Op::AccountEscape, &[0.3])?;
            }
            if !self.wait_for_interval(
                || {
                    self.action(Op::ReadAccounts, &[])?;
                    if self.scalar(Op::AccountLineCount, &[])? != 1.
                        || !self.flag(Op::AccountSelectionMatches, &[])?
                    {
                        return Ok(false);
                    }
                    self.action(Op::ReadAccountLogin, &[1.])?;
                    self.flag(Op::HasAccountLogin, &[])
                },
                4.,
                0.2,
            )? {
                self.action(Op::AccountFailure, &[9.])?;
            }
            return Ok(());
        }
        if !self.flag(Op::HasSelectedAccount, &[])? {
            self.action(Op::AccountFailure, &[4.])?;
        }
        self.action(Op::ClickSelectedAccount, &[0.8])?;
        self.action(Op::ReadExpectedAccount, &[])?;
        if !self.wait_for_interval(
            || {
                self.action(Op::ReadAccounts, &[])?;
                Ok(self.scalar(Op::AccountLineCount, &[])? == 1.
                    && self.flag(Op::AccountSelectionMatches, &[])?)
            },
            8.,
            0.3,
        )? {
            self.action(Op::AccountFailure, &[5.])?;
        }
        Ok(())
    }
    fn finish_current_account(&self) -> Result {
        let escaped = Cell::new(false);
        let world_since = Cell::new(None);
        let confirmed = self.wait_for_interval(
            || {
                let [scene, sequence, _] = self.call(Op::AccountReturnScene, &[])?;
                if scene == 2. {
                    let now = self.scalar(Op::Now, &[])?;
                    let Some((began, first_frame)) = world_since.get() else {
                        world_since.set(Some((now, sequence)));
                        return Ok(false);
                    };
                    return Ok(sequence != first_frame && now - began >= 0.5);
                }
                world_since.set(None);
                if scene == 1. && !escaped.replace(true) {
                    self.action(Op::AccountEscape, &[0.])?;
                }
                Ok(false)
            },
            12.,
            0.25,
        )?;
        if !confirmed {
            self.action(Op::AccountFailure, &[10.])?;
        }
        Ok(())
    }
    fn run_accounts(&self) -> Result {
        self.action(Op::CreateAccountCycle, &[])?;
        let maximum = (self.scalar(Op::MaximumAccountCount, &[])? as i32).clamp(1, 100);
        // Identify the saved account before applying its profile. The legacy
        // path still starts in the world when independent profiles are disabled.
        if self.flag(Op::IndependentAccountConfig, &[])? {
            self.action(Op::LogoutAccount, &[])?;
            self.action(Op::ReadAccountLogin, &[0.])?;
            if !self.flag(Op::HasAccountLogin, &[])? {
                self.action(Op::AccountFailure, &[7.])?;
            }
            self.action(Op::ClickAccountLogin, &[])?;
            self.action(Op::ResetAccountLoggedIn, &[])?;
            self.action(Op::NavEnsureMain, &[180.])?;
        }
        self.action(Op::RunAccountDaily, &[])?;
        if maximum == 1 {
            self.finish_current_account()?;
            if self.flag(Op::HasInfo, &[])? {
                self.action(Op::AccountCountInfo, &[1.])?;
            }
            return Ok(());
        }
        self.action(Op::LogoutAccount, &[])?;
        self.action(Op::CompleteCurrentAccount, &[])?;
        loop {
            if self.flag(Op::HasInfo, &[])? {
                let completed = self.scalar(Op::AccountCycleCount, &[])?;
                self.action(Op::AccountCountInfo, &[completed])?;
            }
            let at_limit = self.scalar(Op::AccountCycleCount, &[])? >= maximum as f64;
            self.action(Op::ChooseAccount, &[(!at_limit) as u8 as f64])?;
            if at_limit || !self.flag(Op::HasSelectedAccount, &[])? {
                return Ok(());
            }
            self.action(Op::ReadAccountLogin, &[0.])?;
            if !self.flag(Op::HasAccountLogin, &[])? {
                self.action(Op::AccountFailure, &[7.])?;
            }
            self.action(Op::ClickAccountLogin, &[])?;
            self.action(Op::ResetAccountLoggedIn, &[])?;
            self.action(Op::NavEnsureMain, &[180.])?;
            self.action(Op::RunAccountDaily, &[])?;
            self.action(Op::CompleteSelectedAccount, &[])?;
            self.action(Op::LogoutAccount, &[])?;
            self.action(Op::ReadCurrentAccount, &[])?;
            if !self.flag(Op::LoggedOutAccountMatches, &[])? {
                self.action(Op::AccountFailure, &[8.])?;
            }
        }
    }
    pub(in crate::services) fn run_account_method(
        &self,
        method: Method,
        a: &[f64],
    ) -> Result<[f64; 3]> {
        match method {
            Method::NormalizeAccount => {
                self.action(Op::LowerTrimAccount, &[])?;
                self.action(Op::RemoveAccountWhitespace, &[])?;
                self.action(Op::ReplaceAccountZeros, &[])?;
                self.action(Op::ReplaceAccountDomain, &[])?;
            }
            Method::CompleteAccount => {
                self.action(Op::NormalizeCycleAccount, &[])?;
                if self.flag(Op::NormalizedAccountEmpty, &[])? {
                    self.action(Op::AccountFailure, &[0.])?;
                }
                self.action(Op::InsertCompletedAccount, &[])?;
            }
            Method::AccountCompleted => {
                self.action(Op::NormalizeCycleAccount, &[])?;
                return self.call(Op::CycleContainsAccount, &[]);
            }
            Method::NextAccount => {
                for index in 0..a[0] as usize {
                    if !self.flag(Op::NextAccountNameEmpty, &[index as f64])?
                        && !self.flag(Op::NextAccountCompleted, &[index as f64])?
                    {
                        return Ok([index as f64, 0., 0.]);
                    }
                }
                return Ok([-1., 0., 0.]);
            }
            Method::ReadAccounts => self.read_accounts()?,
            Method::CurrentAccount => self.current_account()?,
            Method::LogoutAccount => self.logout_account()?,
            Method::ChooseAccount => self.choose_account(a[0] != 0.)?,
            Method::RunAccounts => self.run_accounts()?,
            Method::AccountCount => return self.call(Op::AccountCycleCount, &[]),
            _ => return Err(INVALID_ACTION),
        }
        Ok([0.; 3])
    }
}
