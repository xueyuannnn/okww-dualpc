// Preserve the original treatment of unordered floating-point bounds.
#![allow(clippy::manual_range_contains)]
use crate::services::*;
// Scroll on the challenge name. The material cards consume the wheel horizontally.
const BOOK_WHEEL_POINT: [f64; 2] = [0.53, 0.55];
impl Host {
    fn retry_limit(&self) -> Result<i32> {
        if self.flag(Op::InCombat, &[])?
            || self.flag(Op::RetryingStep, &[])?
            || !self.flag(Op::RecoveryEnabled, &[])?
        {
            return Ok(0);
        }
        let count = self.scalar(Op::CatalogCount, &[])? as usize;
        for index in 0..count {
            if self.flag(Op::IsCurrentTrigger, &[index as f64])? {
                return Ok(0);
            }
        }
        Ok((self.scalar(Op::RecoveryLimit, &[])? as i32).clamp(1, 10))
    }
    fn retry(&self, label: f64, operation: impl Fn() -> Result) -> Result {
        let limit = self.retry_limit()?;
        let previous = self.flag(Op::RetryingStep, &[])?;
        self.action(Op::SetRetryingStep, &[1.])?;
        let result = (|| {
            let mut attempt = 0;
            loop {
                if operation().is_ok() {
                    break;
                }
                if self.scalar(Op::ExceptionKind, &[])? != 2. || attempt >= limit {
                    return Err(HOST_ERROR);
                }
                self.action(Op::ClearException, &[])?;
                if self.flag(Op::HasInfo, &[])? {
                    self.action(
                        Op::RecoveryNotice,
                        &[label, (attempt + 1) as f64, limit as f64],
                    )?;
                }
                self.action(Op::Sleep, &[0.5])?;
                self.action(Op::Refresh, &[])?;
                attempt += 1;
            }
            Ok(())
        })();
        let restored = self.action(Op::SetRetryingStep, &[previous as u8 as f64]);
        result.and(restored)
    }
    fn in_realm(&self) -> Result<bool> {
        Ok(self.flag(Op::RealmIcon, &[0.7])?
            && self.flag(Op::InTeam, &[])?
            && !self.flag(Op::WorldIcon, &[0.55])?)
    }
    fn in_world(&self) -> Result<bool> {
        Ok(self.flag(Op::WorldIcon, &[0.55])?
            && self.flag(Op::InTeam, &[])?
            && !self.flag(Op::RealmIcon, &[0.7])?)
    }
    fn wait_team_step(&self, timeout: f64, required: bool, back: bool) -> Result<bool> {
        let success = self.observe(
            || {
                if self.flag(Op::InTeam, &[])? {
                    return Ok(true);
                }
                if back && self.flag(Op::CanBackToWorld, &[])? {
                    self.action(Op::Key, &[0., 2.])?;
                }
                Ok(false)
            },
            timeout,
            0.,
        )?;
        if !success && required {
            self.fail(0.)?;
        }
        if success {
            self.action(Op::Sleep, &[0.5])?;
        }
        Ok(success)
    }
    fn wait_team(&self, timeout: f64, required: bool, back: bool) -> Result<bool> {
        if !required {
            return self.wait_team_step(timeout, required, back);
        }
        let success = Cell::new(false);
        self.retry(0., || {
            success.set(self.wait_team_step(timeout, required, back)?);
            Ok(())
        })?;
        Ok(success.get())
    }
    fn confirm(&self, right: bool) -> Result {
        if !self.flag(Op::FindConfirm, &[right as u8 as f64])? {
            return self.fail(1.);
        }
        self.action(Op::ClickFound, &[2.])
    }
    fn exit_realm(&self, timeout: f64) -> Result {
        self.action(Op::Key, &[0., 1.])?;
        if self.observe(|| self.flag(Op::FindExit, &[0.7]), 3., 0.)? {
            self.action(Op::Sleep, &[0.5])?;
            self.action(Op::ClickExitLeft, &[1.])?;
        } else if self.flag(Op::FindConfirm, &[1.])? {
            self.confirm(true)?;
        }
        if !self.observe(
            || {
                if self.flag(Op::DesktopCapture, &[])? {
                    self.in_world()
                } else {
                    Ok(self.flag(Op::InTeam, &[])? && !self.in_realm()?)
                }
            },
            timeout,
            0.,
        )? {
            return self.fail(2.);
        }
        self.action(Op::Sleep, &[0.5])
    }
    fn ensure_main(&self, timeout: f64, back: bool, allow_book: bool) -> Result {
        if allow_book && self.flag(Op::BookVisible, &[])? {
            self.action(Op::SetLoggedIn, &[1.])?;
            return Ok(());
        }
        self.retry(1., || {
            let duration = if self.flag(Op::LoggedIn, &[])? {
                timeout
            } else {
                600.
            };
            if !self.observe(
                || {
                    if self.flag(Op::InTeam, &[])? {
                        self.action(Op::SetLoggedIn, &[1.])?;
                        if self.in_realm()? {
                            self.exit_realm(120.)?;
                        }
                        return Ok(true);
                    }
                    if self.flag(Op::Login, &[])? || self.flag(Op::MonthlyCard, &[])? {
                        return Ok(false);
                    }
                    if back
                        && !self.flag(Op::LeaveFailedChallenge, &[])?
                        && self.flag(Op::CanBackToWorld, &[])?
                    {
                        self.action(Op::Key, &[0., 2.])?;
                    }
                    Ok(false)
                },
                duration,
                0.,
            )? {
                return self.fail(3.);
            }
            self.action(Op::Sleep, &[0.5])
        })
    }
    fn guarded_keys(&self, operation: impl Fn() -> Result) -> Result {
        match operation() {
            Ok(()) => Ok(()),
            Err(code) => {
                self.action(Op::ReleaseInput, &[])?;
                Err(code)
            }
        }
    }
    fn verified_book_page(&self) -> Result {
        self.action(Op::Refresh, &[])?;
        if self.flag(Op::GuidePageMatches, &[])? {
            return Ok(());
        }
        for attempt in 0..3 {
            self.action(Op::GuidePageOpen, &[])?;
            self.action(Op::GuidePageSelect, &[])?;
            if self.wait_for_interval(|| self.flag(Op::GuidePageMatches, &[]), 5., 0.25)? {
                return Ok(());
            }
            if attempt < 2 {
                self.action(Op::GuidePageRetryInfo, &[(attempt + 1) as f64])?;
            }
        }
        self.action(Op::GuidePageFailure, &[])?;
        Err(HOST_ERROR)
    }
    fn wait_book_tab(&self, timeout: f64, settle: f64, local: bool) -> Result<bool> {
        self.observe(
            || {
                self.action(Op::ClearTab, &[])?;
                Ok(
                    (local || !self.flag(Op::InTeam, &[])?)
                        && self.flag(Op::FindBookTab, &[0.6])?,
                )
            },
            timeout,
            settle,
        )
    }
    fn click_guide_icon(&self) -> Result {
        self.action(Op::KeyDown, &[1.])?;
        self.guarded_keys(|| {
            self.action(Op::Sleep, &[0.05])?;
            self.action(Op::ClickRelative, &[0.77, 0.05, 0.])?;
            self.action(Op::Sleep, &[0.02])?;
            self.action(Op::KeyUp, &[1.])
        })
    }
    fn open_local_book(&self) -> Result {
        self.action(Op::Refresh, &[])?;
        let already_open = self.flag(Op::BookVisible, &[])?;
        if !already_open {
            self.ensure_main(30., true, false)?;
            self.action(Op::Key, &[5., 0.])?;
        }
        let mut opened = self.wait_book_tab(3., 0.3, true)?;
        if !opened && !self.flag(Op::BookVisible, &[])? && self.flag(Op::InTeam, &[])? {
            self.click_guide_icon()?;
            opened = self.wait_book_tab(3., 0.3, true)?;
        }
        if !opened {
            return if !self.flag(Op::BookVisible, &[])? && self.flag(Op::InTeam, &[])? {
                self.fail(21.)
            } else {
                self.fail(4.)
            };
        }
        self.action(Op::ClickTab, &[1.5])?;
        if !self.flag(Op::BookVisible, &[])? && self.flag(Op::InTeam, &[])? {
            return self.fail(5.);
        }
        Ok(())
    }
    fn open_book(&self, reuse_existing: bool) -> Result {
        let desktop = self.flag(Op::DesktopCapture, &[])?;
        if desktop && self.flag(Op::LocalDesktopGuide, &[])? {
            return self.retry(2., || self.open_local_book());
        }
        self.retry(2., || {
            if reuse_existing {
                self.action(Op::Refresh, &[])?;
                self.action(Op::ClearTab, &[])?;
                let recognized = !self.flag(Op::InTeam, &[])?
                    && self.flag(Op::FindBookTab, &[0.6])?
                    && self.wait_book_tab(0.8, 0.15, false)?;
                // A delayed sidebar redraw should not close an already open guide.
                let guide_open = !recognized && desktop && self.flag(Op::BookVisible, &[])?;
                if recognized || (guide_open && self.wait_book_tab(3., 0.15, false)?) {
                    self.action(Op::ClickTab, &[1.5])?;
                    if !self.flag(Op::InTeam, &[])? {
                        return Ok(());
                    }
                } else if guide_open && self.flag(Op::BookVisible, &[])? {
                    return self.fail(4.);
                }
            }
            self.ensure_main(30., true, false)?;
            if self.flag(Op::InTeam, &[])? {
                self.action(Op::Key, &[5., 4.])?;
            }
            if self.flag(Op::InTeam, &[])? {
                self.click_guide_icon()?;
                self.action(Op::Sleep, &[4.])?;
            }
            let opened = self.wait_book_tab(3., 0.5, false)?;
            if !opened {
                if desktop && self.flag(Op::InTeam, &[])? {
                    return self.fail(21.);
                }
                return self.fail(4.);
            }
            self.action(Op::ClickTab, &[1.5])?;
            if self.flag(Op::InTeam, &[])? {
                return self.fail(5.);
            }
            Ok(())
        })
    }
    fn select_monster(&self, max_pages: f64) -> Result {
        if self.flag(Op::NormalizedNameEmpty, &[])? || !(1. ..=100.).contains(&max_pages) {
            return self.fail(6.);
        }
        self.action(Op::ClickRelative, &[0.13, 0.14, 0.2])?;
        self.action(Op::KeyDown, &[2.])?;
        self.guarded_keys(|| {
            self.action(Op::Key, &[3., 0.])?;
            self.action(Op::KeyUp, &[2.])
        })?;
        self.action(Op::Key, &[4., 0.])?;
        self.action(Op::ClickRelative, &[0.354, 0.137, 0.5])?;
        self.action(Op::Scroll, &[80., 0.25, 0.5])?;
        self.action(Op::Sleep, &[0.6])?;
        self.action(Op::BuildExpectedName, &[])?;
        let mut repeated = 0;
        for _page in 0..max_pages as i32 {
            self.action(Op::Refresh, &[])?;
            let count = self.scalar(Op::ReadMonsterText, &[0.7])? as usize;
            self.action(Op::ClearFingerprint, &[])?;
            for index in 0..count {
                self.action(Op::NormalizeMonsterLine, &[index as f64])?;
                if self.flag(Op::MonsterNameMatches, &[])? {
                    self.action(Op::ClickMonsterLine, &[index as f64, 0.5])?;
                    return Ok(());
                }
                let y = self.scalar(Op::MonsterLineY, &[index as f64])?;
                let rounded = self.scalar(Op::PixelRound, &[y / 8.])?;
                self.action(Op::AppendFingerprint, &[rounded])?;
            }
            repeated = if !self.flag(Op::FingerprintEmpty, &[])?
                && self.flag(Op::FingerprintMatches, &[])?
            {
                repeated + 1
            } else {
                0
            };
            if repeated >= 2 {
                break;
            }
            self.action(Op::StoreFingerprint, &[])?;
            self.action(Op::Scroll, &[-4., 0.25, 0.65])?;
            self.action(Op::Sleep, &[0.45])?;
        }
        self.fail(7.)
    }
    fn category(&self, after: f64) -> Result {
        let kind = self.scalar(Op::CategoryKind, &[])? as i32;
        let row = match kind {
            0 => 0.4,
            1 => 0.3,
            2 => 0.49,
            3 => 0.73,
            4 => 0.61,
            5 => 0.83,
            6 => 0.86,
            _ => return self.fail(8.),
        };
        self.action(Op::Refresh, &[])?;
        if self.flag(Op::FindBookCategory, &[])? {
            return self.action(Op::ClickFound, &[after]);
        }
        self.action(Op::Sleep, &[0.4])?;
        if kind == 6 {
            self.action(Op::ClickRelative, &[0.356, 0.882, after])?;
        }
        self.action(Op::ClickRelative, &[0.24, row, after])
    }
    fn waypoint(&self) -> Result<bool> {
        self.action(Op::ClearWaypoint, &[])?;
        for index in 0..2 {
            if self.flag(Op::FindWaypoint, &[index as f64, 0.6])?
                && (!self.flag(Op::WaypointExists, &[])?
                    || self.scalar(Op::ItemConfidence, &[])?
                        > self.scalar(Op::WaypointConfidence, &[])?)
            {
                self.action(Op::StoreWaypoint, &[])?;
            }
        }
        self.flag(Op::WaypointExists, &[])
    }
    fn teleport(&self) -> Result {
        self.action(Op::Sleep, &[2.])?;
        let count = self.scalar(Op::WaypointCandidates, &[])? as usize;
        let frame = self.call(Op::WaypointFrameSize, &[])?;
        let mut candidates: Vec<(usize, f64, f64)> = Vec::new();
        let dedupe = (frame[0] / 1920. * 30.).max(1.);
        for index in 0..count.min(256) {
            let point = self.call(Op::WaypointGeometry, &[index as f64])?;
            if !candidates
                .iter()
                .any(|(_, x, y)| (point[0] - x).abs() <= dedupe && (point[1] - y).abs() <= dedupe)
            {
                candidates.push((index, point[0], point[1]));
            }
        }
        let distance = |x: f64, y: f64| (x - frame[0] / 2.).powi(2) + (y - frame[1] / 2.).powi(2);
        candidates.sort_by(|a, b| distance(a.1, a.2).total_cmp(&distance(b.1, b.2)));
        if candidates.is_empty() {
            return self.fail(9.);
        }
        let mut travel = false;
        for (index, _, _) in candidates {
            self.action(Op::SelectWaypointCandidate, &[index as f64])?;
            self.action(Op::ClickWaypoint, &[1.])?;
            if self.observe(|| self.flag(Op::FindTravel, &[]), 3., 0.)? {
                travel = true;
                break;
            }
            self.action(Op::CloseWaypointSelection, &[])?;
        }
        if !travel {
            return self.fail(10.);
        }
        self.action(Op::ClickTravelRight, &[1.])?;
        self.wait_team(20., true, false)?;
        self.action(Op::Sleep, &[2.])
    }
    fn heal(&self) -> Result {
        self.ensure_main(120., true, false)?;
        self.action(Op::DefaultBookName, &[])?;
        self.open_book(false)?;
        self.action(Op::CrownlessName, &[self.scalar(Op::LanguageKind, &[])?])?;
        self.select_monster(40.)?;
        self.action(Op::ClickRelative, &[0.89, 0.92, 1.])?;
        if !self.observe(|| self.waypoint(), 6., 0.)? {
            return self.fail(11.);
        }
        self.teleport()?;
        self.action(Op::Sleep, &[5.])
    }
    fn wait_travel(&self) -> Result {
        self.retry(3., || {
            if !self.observe(|| self.flag(Op::TravelButton, &[]), 10., 0.)? {
                return self.fail(12.);
            }
            Ok(())
        })
    }
    fn start_challenge(&self) -> Result {
        self.retry(4., || {
            let found = self.observe(
                || {
                    if self.flag(Op::FindStartChallenge, &[])? {
                        self.action(Op::StoreMatchPoint, &[])?;
                        return Ok(true);
                    }
                    if self.flag(Op::FindChallengeText, &[])? {
                        self.action(Op::StoreTextPoint, &[])?;
                        return Ok(true);
                    }
                    if self.flag(Op::NoEchoDrop, &[])? {
                        if !self.flag(Op::AdvancedSkillMode, &[])? {
                            return self.fail(13.).map(|_| false);
                        }
                        self.confirm(true)?;
                    }
                    Ok(false)
                },
                10.,
                0.2,
            )?;
            if !found {
                return self.fail(14.);
            }
            self.action(Op::Sleep, &[0.5])?;
            self.action(Op::ClickPoint, &[1.])?;
            self.observe(|| self.flag(Op::SkipConfirm, &[]), 3., 0.)?;
            Ok(())
        })
    }
    fn book_scroll(&self, serial: f64, total: f64, top: f64) -> Result<f64> {
        if serial < 1. || total < 1. || serial > total || top < 0. || top >= 0.8806 {
            self.fail(15.)?;
        }
        let count = self.scalar(Op::StructureCount, &[])? as usize;
        let mut sum = 0_i32;
        let mut cross = 0;
        for index in 0..count {
            let n = self.scalar(Op::StructureValue, &[index as f64])? as i32;
            if n <= 0 {
                self.fail(16.)?;
            }
            sum = sum.wrapping_add(n);
            if serial > sum as f64 {
                cross += 1;
            } else {
                break;
            }
        }
        let height = 0.8806
            - top
            - if count == 0 {
                0.
            } else {
                (count - 1) as f64 * 0.028
            };
        if height <= 0. {
            self.fail(17.)?;
        }
        let value = top + height / total * serial + cross as f64 * 0.028;
        // std::min keeps the first operand when the second is unordered.
        Ok(if value < 0.8806 { value } else { 0.8806 })
    }
    fn book_page_same(&self, count: usize) -> Result<bool> {
        for i in 0..count {
            let evidence = self.call(Op::CompareBookRows, &[i as f64, i as f64, 1.])?;
            // A top-clipped title crop may be blank. Its stationary button and
            // at least two intact rows still confirm the same ordered page.
            if (evidence[0] < 0.86 && !(i == 0 && count >= 3 && evidence[2] != 0.))
                || evidence[1].abs() > 0.008
            {
                return Ok(false);
            }
        }
        Ok(count > 0)
    }
    fn book_page_overlap(&self, previous: usize, current: usize) -> Result<Option<(usize, bool)>> {
        let mut best = None;
        let mut best_score = 0.;
        let mut ambiguous = false;
        for offset in 0..previous {
            let overlap = (previous - offset).min(current);
            if overlap < 2 {
                continue;
            }
            let mut matched = 0;
            let mut score = 0.;
            let mut invalid = false;
            let mut displacement: Option<f64> = None;
            for i in 0..overlap {
                let evidence = self.call(Op::CompareBookRows, &[(offset + i) as f64, i as f64])?;
                let value = evidence[0];
                if value >= 0.82
                    && evidence[1] >= -0.008
                    && displacement.is_none_or(|dy| (dy - evidence[1]).abs() <= 0.012)
                {
                    displacement.get_or_insert(evidence[1]);
                    matched += 1;
                    score += value;
                } else if i != 0 && i + 1 != overlap {
                    invalid = true;
                }
            }
            // The first row can be clipped by the viewport edge. Two intact rows
            // still establish the same ordered suffix and its absolute position.
            let quality = matched as f64 + score / overlap as f64;
            if !invalid && matched >= 2 {
                if quality > best_score + 0.08 {
                    best = Some((offset, displacement.is_some_and(|dy| dy > 0.008)));
                    best_score = quality;
                    ambiguous = false;
                } else if (quality - best_score).abs() <= 0.08 {
                    ambiguous = true;
                }
            }
        }
        Ok(if ambiguous { None } else { best })
    }
    fn settled_book_overlap(
        &self,
        previous: usize,
        current: &mut usize,
    ) -> Result<Option<(usize, bool)>> {
        for sample in 0..3 {
            if let Some(offset) = self.book_page_overlap(previous, *current)? {
                return Ok(Some(offset));
            }
            if sample < 2 {
                self.action(Op::Sleep, &[0.2])?;
                *current = self.scalar(Op::ReadProceedRows, &[])? as usize;
            }
        }
        Ok(None)
    }
    fn locate_book_entry(&self, serial: f64, total: f64, from_end: bool) -> Result<usize> {
        if !serial.is_finite()
            || serial.fract() != 0.
            || !total.is_finite()
            || total.fract() != 0.
            || serial < 1.
            || serial > total
            || total > 1000.
        {
            self.fail(15.)?;
            return Err(HOST_ERROR);
        }
        let mut count = 0_usize;
        let mut top_ready = false;
        let [wheel_x, wheel_y] = BOOK_WHEEL_POINT;
        // A category can already be at its first page. Observe it before
        // issuing a reset that would restart the list's rebound animation.
        if !from_end {
            count = self.scalar(Op::ReadProceedRows, &[])? as usize;
            let at_top = |rows| -> Result<bool> {
                let boundary = self.scalar(Op::BookAtTop, &[0.])?;
                Ok(boundary == 1. || (boundary < 0. && rows as f64 == total))
            };
            if count > 0 && at_top(count)? {
                self.action(Op::StoreBookRows, &[])?;
                self.action(Op::Sleep, &[0.2])?;
                let observed = self.scalar(Op::ReadProceedRows, &[])? as usize;
                top_ready = observed == count && self.book_page_same(count)? && at_top(observed)?;
                count = observed;
            }
        }
        for reset in 0..3 {
            if top_ready {
                break;
            }
            self.action(
                Op::Scroll,
                &[if from_end { -100. } else { 100. }, wheel_x, wheel_y],
            )?;
            self.action(Op::Sleep, &[0.45])?;
            count = self.scalar(Op::ReadProceedRows, &[])? as usize;
            // Repeated reset gestures can keep restarting the guide's rebound.
            // Observe in place until two consecutive pages are stationary.
            for _ in 0..6 {
                self.action(Op::StoreBookRows, &[])?;
                self.action(Op::Sleep, &[0.2])?;
                let observed = self.scalar(Op::ReadProceedRows, &[])? as usize;
                let stable = observed == count && count > 0 && self.book_page_same(count)?;
                count = observed;
                if stable {
                    let boundary = self.scalar(Op::BookAtTop, &[f64::from(from_end)])?;
                    top_ready = boundary == 1. || (boundary < 0. && reset >= 1);
                    break;
                }
            }
            if top_ready {
                break;
            }
        }
        if !top_ready {
            self.action(Op::BookSelectionFailure, &[serial, total, 0.])?;
            return Err(HOST_ERROR);
        }
        let mut first = 1_usize;
        let mut stalled = 0;
        let mut target = None;
        for _ in 0..(total as usize * 6 + 24) {
            self.action(Op::Checkpoint, &[])?;
            let requested = if from_end {
                count.saturating_sub(serial as usize) + 1
            } else {
                serial as usize
            };
            if from_end && count < (serial as usize) {
                break;
            }
            if requested >= first && requested < first + count {
                let index = requested - first;
                self.action(Op::StoreBookRows, &[])?;
                self.action(Op::Sleep, &[0.2])?;
                let observed = self.scalar(Op::ReadProceedRows, &[])? as usize;
                if observed == count && self.book_page_same(count)? {
                    target = Some(index);
                    break;
                }
                // An appearing or disappearing first row changes every ordinal.
                // Restart from the list boundary instead of clicking by the old offset.
                self.action(Op::BookSelectionFailure, &[serial, total, 1.])?;
                return Err(HOST_ERROR);
            }
            self.action(Op::StoreBookRows, &[])?;
            self.action(Op::Scroll, &[-2., wheel_x, wheel_y])?;
            self.action(Op::Sleep, &[0.45])?;
            let mut observed = self.scalar(Op::ReadProceedRows, &[])? as usize;
            if let Some((offset, moved)) = self.settled_book_overlap(count, &mut observed)? {
                stalled = if offset != 0 || moved { 0 } else { stalled + 1 };
                first += offset;
                count = observed;
            } else {
                // Return toward the last verified page; never assign a guessed ordinal.
                self.action(Op::Scroll, &[1., wheel_x, wheel_y])?;
                self.action(Op::Sleep, &[0.35])?;
                let mut recovered = self.scalar(Op::ReadProceedRows, &[])? as usize;
                if let Some((offset, _)) = self.settled_book_overlap(count, &mut recovered)? {
                    first += offset;
                    count = recovered;
                } else {
                    self.action(Op::BookSelectionFailure, &[serial, total, 2.])?;
                    return Err(HOST_ERROR);
                }
                stalled += 1;
            }
            if stalled >= 5 {
                break;
            }
        }
        let Some(index) = target else {
            self.action(Op::BookSelectionFailure, &[serial, total, 1.])?;
            return Err(HOST_ERROR);
        };
        Ok(index)
    }
    fn locate_last_book_entry(&self, serial: f64, total: f64) -> Result<usize> {
        let [wheel_x, wheel_y] = BOOK_WHEEL_POINT;
        for attempt in 0..=4 {
            if attempt > 0 {
                self.action(Op::Scroll, &[-100., wheel_x, wheel_y])?;
                self.action(Op::Sleep, &[0.45])?;
            }
            for _ in 0..if attempt == 0 { 1 } else { 8 } {
                let count = self.scalar(Op::ReadProceedRows, &[])? as usize;
                if count >= 2 && self.scalar(Op::BookAtTop, &[2.])? == 1. {
                    self.action(Op::StoreBookRows, &[])?;
                    self.action(Op::Sleep, &[0.3])?;
                    let observed = self.scalar(Op::ReadProceedRows, &[])? as usize;
                    if observed == count
                        && self.scalar(Op::BookAtTop, &[2.])? == 1.
                        && self.book_page_same(count)?
                    {
                        return Ok(count - 1);
                    }
                } else if attempt != 0 {
                    self.action(Op::Sleep, &[0.25])?;
                }
            }
        }
        self.action(Op::BookSelectionFailure, &[serial, total, 3.])?;
        Err(HOST_ERROR)
    }
    fn select_entry(&self, serial: f64, total: f64, mode: f64) -> Result<bool> {
        let from_end = mode == 1.;
        let selected = Cell::new(0);
        self.retry(2., || {
            let index = if mode == 2. {
                self.locate_last_book_entry(serial, total)?
            } else {
                self.locate_book_entry(serial, total, from_end)?
            };
            selected.set(index);
            Ok(())
        })?;
        let index = selected.get();
        self.action(Op::StoreBookRows, &[])?;
        let click = [index as f64, 0.6, if from_end { -serial } else { serial }];
        let confirmed = Cell::new(false);
        let wait_for_entry = || self.observe(
            || {
                if self.flag(Op::FindNextInterface, &[])? {
                    return Ok(true);
                }
                if !confirmed.get()
                    && self.flag(Op::WeeklyTeleport, &[])?
                    && self.flag(Op::EarlyTeleportWarning, &[])?
                {
                    self.confirm(true)?;
                    confirmed.set(true);
                }
                Ok(false)
            },
            10.,
            0.5,
        );
        self.action(Op::ClickProceedRow, &click)?;
        if !wait_for_entry()? {
            // A missed click leaves the same list visible. Never retry across
            // a changed list, an intervening dialog, or a confirmed warning.
            if !confirmed.get() && self.flag(Op::BookEntryStillVisible, &[index as f64])? {
                self.action(Op::Sleep, &[0.25])?;
                if self.flag(Op::BookEntryStillVisible, &[index as f64])? {
                    self.action(Op::ClickProceedRow, &click)?;
                    if wait_for_entry()? {
                        return self.flag(Op::NextIsTeamClose, &[]);
                    }
                }
            }
            self.action(Op::BookEntryTransitionFailure, &[index as f64])?;
            self.fail(20.)?;
        }
        self.flag(Op::NextIsTeamClose, &[])
    }
    pub(in crate::services) fn run_navigation(
        &self,
        method: Method,
        a: &[f64],
    ) -> Result<[f64; 3]> {
        let mut value = 0.;
        match method {
            Method::BookScroll => value = self.book_scroll(a[0], a[1], a[2])?,
            Method::RetryLimit => value = self.retry_limit()? as f64,
            Method::Retry => self.retry(-1., || self.action(Op::Operation, &[]))?,
            Method::Observe => {
                value = self.observe(|| self.flag(Op::Condition, &[]), a[0], a[1])? as u8 as f64
            }
            Method::WaitMatch => {
                value = self.observe(|| self.flag(Op::FindNamed, &[]), a[0], a[1])? as u8 as f64
            }
            Method::InRealm => value = self.in_realm()? as u8 as f64,
            Method::InWorld => value = self.in_world()? as u8 as f64,
            Method::WaitTeam => value = self.wait_team(a[0], a[1] != 0., a[2] != 0.)? as u8 as f64,
            Method::Confirm => self.confirm(a[0] != 0.)?,
            Method::ExitRealm => self.exit_realm(a[0])?,
            Method::EnsureMain => {
                self.ensure_main(a[0], a[1] != 0., a.get(2).is_some_and(|v| *v != 0.))?
            }
            Method::OpenBook => self.open_book(a.first().is_some_and(|v| *v != 0.))?,
            Method::VerifiedBookPage => self.verified_book_page()?,
            Method::SelectMonster => self.select_monster(a[0])?,
            Method::Category => self.category(a[0])?,
            Method::Waypoint => value = self.waypoint()? as u8 as f64,
            Method::Teleport => self.teleport()?,
            Method::Heal => self.heal()?,
            Method::Travel => self.wait_travel()?,
            Method::StartChallenge => self.start_challenge()?,
            Method::SelectEntry => value = self.select_entry(a[0], a[1], a[2])? as u8 as f64,
            _ => return Err(INVALID_ACTION),
        }
        Ok([value, 0., 0.])
    }
}
