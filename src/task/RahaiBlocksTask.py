import re

import numpy as np
from ok import BaseTask

from src.task.rahai_blocks import (
    CELL, HEIGHT, WIDTH, canonical_frame, choose_move, clear_lines, drag_correction, preview_matches, read_board,
)
from src.task.native_activity import NativeActivity


STAGE_PROGRESS = re.compile(r"进行中.*?(\d+)\s*[/／]\s*(\d+)")
STAGE_STATUS = re.compile(r"进行中|已(?:通关|完成)|完成前置关卡后解锁|(?:\d+\s*(?:天|小时|分钟))")
SCORE_GOAL = 9999
SCORE_SETTLEMENT = re.compile(r"是否结算挑战.*当前积分\s*[:：]?\s*(\d+)")
SCORE_RESULT = re.compile(r"最终积分\s*[:：]?\s*(\d+)")


class ChallengeFailed(RuntimeError):
    pass


class RahaiBlocksTask(NativeActivity, BaseTask):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.name = "3.8 拉海洛方块·逆转"
        self.description = "从活动关卡列表开始，挑战所有已解锁且未通关的关卡。请保持简体中文 PC 客户端在前台。"
        self.group_name = "Daily Activities"
        self.supported_languages = ["zh_CN"]

    def _event_title(self):
        return self.ocr(.045, .04, .2, .09, match=re.compile(r"拉海洛方块"))

    def _stage_list(self):
        has_title = self._event_title()
        boxes = self.ocr(.045, .18, .965, .79)
        stages = []
        for status in boxes:
            y = status.center()[1] / self.height
            if not (.39 < y < .44 or .74 < y < .79) or not STAGE_STATUS.search(status.name):
                continue
            titles = [box for box in boxes if .18 < (status.y - box.y) / self.height < .23
                      and abs(status.x - box.x) < .025 * self.width]
            if titles:
                title = min(titles, key=lambda box: abs(status.x - box.x))
                stages.append((title, status))
        if not has_title:
            rows = {status.center()[1] / self.height > .5 for _, status in stages}
            if len(rows) != 2 or not self._event_controls():
                return []
        return sorted(stages, key=lambda stage: stage[1].x)

    def _challenge_button(self):
        boxes = self.ocr(.75, .89, .89, .96, match=re.compile(r"开\s*始\s*挑\s*战"))
        return boxes[0] if boxes else None

    def _stage_details(self):
        if not self.ocr(.68, .43, .82, .48, match="关卡目标"):
            return False
        return bool(self._event_title() or (
            self._event_controls() and self._detail_heading() and self._challenge_button()
            and self.ocr(.68, .69, .82, .75, match="通关奖励")
            and self.ocr(.68, .48, .82, .60, match=re.compile(r"收集奖章|积分"))
        ))

    def _detail_heading(self):
        for box in self.ocr(.675, .125, .95, .181):
            if match := re.fullmatch(r"\s*(.+?)\s*[·・•]\s*(简单|困难|积分挑战)\s*", box.name):
                return "".join(match[1].split())
        return None

    def _event_controls(self):
        frame = canonical_frame(self.frame)
        if frame is None:
            return False
        # The information circle and four-point close control flank the event.
        info = frame[51:88, 1683:1721].min(axis=2) > 200
        close = frame[44:94, 1900:1958].min(axis=2) > 200
        return np.count_nonzero(info) > 370 and np.count_nonzero(close) > 145

    def _swipe_stage_list(self, interaction, direction, distance):
        if not interaction.clickable():
            raise RuntimeError("请将鸣潮窗口保持在前台。")
        # List inertia can carry a long swipe past an entire card. Keep adjacent views overlapping.
        left = round(self.width * (.545 - distance / 2))
        right = round(self.width * (.545 + distance / 2))
        y = round(self.height * .49)
        start, end = (right, left) if direction > 0 else (left, right)
        interaction.swipe(start, y, end, y, .650)
        self.sleep(.55)

    def _scroll_stages(self, interaction, direction, stages):
        self._swipe_stage_list(interaction, direction, .29)
        stages_after = self.wait_until(self._stage_list, time_out=5)
        if not stages_after:
            raise RuntimeError("滑动后无法识别拉海洛方块关卡列表。")
        previous_columns = {"".join(title.name.split()): status.x for title, status in stages}
        current_columns = {"".join(title.name.split()): status.x for title, status in stages_after}
        moved = previous_columns.keys() != current_columns.keys() or any(
            abs(x - current_columns[name]) > .005 * self.width for name, x in previous_columns.items()
        )
        return stages_after, moved

    def _first_page(self, interaction, stages):
        for _ in range(12):
            stages, moved = self._scroll_stages(interaction, -1, stages)
            if not moved:
                return stages
        raise RuntimeError("无法定位到拉海洛方块关卡列表起点。")

    def _return_to_list(self):
        if self._stage_details():
            self.click(.942, .06, after_sleep=.45)
        stages = self.wait_until(self._stage_list, time_out=5)
        if not stages:
            raise RuntimeError("挑战结束后无法返回关卡列表。")
        return stages

    def _leave_button(self):
        if self.ocr(.33, .45, .67, .52, match=re.compile(r"退出挑战|关卡进度")):
            return self.ocr(.60, .59, .71, .67, match="离开")
        return []

    def _reset_prompt(self):
        return self.ocr(.34, .439, .66, .515, match=re.compile(r"空间不足.*(?:本轮|初始状态)"))

    def _leave_challenge(self):
        if self._stage_details():
            return
        if self._reset_prompt():
            cancel = self.ocr(.29, .59, .38, .67, match=re.compile(r"^取\s*消$"))
            if cancel:
                self.click(cancel[0], after_sleep=.6)
                self.next_frame()
        leave = self._leave_button()
        if not leave and self._event_title() and (self._read_board() or self._score()):
            self.click(.942, .06, down_time=.14, after_sleep=.45)
            leave = self.wait_until(self._leave_button, time_out=5)
        if not leave:
            raise RuntimeError("无法确认退出挑战界面。")
        self.click(leave[0], after_sleep=.45)
        if not self.wait_until(self._stage_details, time_out=5):
            raise RuntimeError("退出挑战后无法返回关卡详情。")

    def _open_stage(self, interaction, stage_name, completed, total):
        def target_card():
            for title, status in self._stage_list():
                progress = STAGE_PROGRESS.search(status.name)
                if ("".join(title.name.split()) == stage_name and progress
                        and tuple(map(int, progress.groups())) == (completed, total)):
                    return title, status
            return None

        def target_details():
            return self._stage_details() and self._detail_heading() == stage_name

        clicks = 0
        for _ in range(4):
            if target_details():
                return
            card = self.wait_until(target_card, time_out=3)
            if not card or clicks == 2:
                break
            title, status = card
            # The card spans about a quarter of the viewport, starting at the title.
            # A status label can remain readable while the card is clipped at an edge.
            x = title.x / self.width + .12
            if not .15 <= x <= .83:
                self._swipe_stage_list(interaction, 1 if x > .83 else -1, .17)
                continue
            y = (title.center()[1] + status.center()[1]) / (2 * self.height)
            self.log_info(f"打开关卡：{title.name}（{completed}/{total}），第 {clicks + 1} 次点击")
            if clicks == 0:
                self.click(x, y, down_time=.14, after_sleep=.45)
            else:
                self.click(status, down_time=.14, after_sleep=.45)
            clicks += 1
            if self.wait_until(target_details, time_out=3):
                return
        raise ChallengeFailed(f"无法确认「{stage_name}」已打开；请查看关卡卡片和详情页。")

    def _challenge(self, interaction, title, completed, total):
        stage_name = "".join(title.name.split())
        self._open_stage(interaction, stage_name, completed, total)

        difficulty = ("简单", "困难")[completed] if total == 2 else "积分挑战"

        def selected():
            return self._detail_heading() == stage_name and self.ocr(
                .68, .125, .96, .181, match=re.compile(difficulty + r"$"))

        if total == 2 and not selected():
            self.click(.085, (.189, .276)[completed], after_sleep=.35)
            if not self.wait_until(selected, time_out=4):
                raise ChallengeFailed(f"无法选择{difficulty}难度。")
        if not self.ocr(.68, .48, .88, .55, match=re.compile(r"积分|奖章")):
            raise ChallengeFailed("无法识别关卡目标。")
        self.log_info(f"开始挑战：{title.name} · {difficulty}")
        for _ in range(2):
            start = self._challenge_button() if selected() else None
            if not start:
                raise ChallengeFailed("未确认当前关卡难度或开始挑战按钮。")
            self.click(start, down_time=.14, after_sleep=1.3)
            self.next_frame()
            if not self._stage_details():
                break
        else:
            raise ChallengeFailed("开始挑战按钮未响应。")
        try:
            if not self.wait_until(self._ready_board, time_out=15):
                self.next_frame()
                self.screenshot("rahai_board_unrecognized")
                raise ChallengeFailed("无法识别棋盘。")
            self._play_and_claim(interaction, score_mode=total == 1, stage_name=stage_name)
        except ChallengeFailed:
            self._leave_challenge()
            raise
        self.log_info(f"已通关：{title.name} · {difficulty}")

    def _play_and_claim(self, interaction, score_mode=False, stage_name=None):
        if not self._play_board(interaction, score_mode=score_mode, stage_name=stage_name):
            self._dismiss_reward()

    def _dismiss_reward(self):
        self.click(.5, .88, after_sleep=.6)
        if not self.wait_until(self._stage_details, time_out=5):
            raise RuntimeError("领取奖励后无法识别关卡详情。")

    def run(self):
        self.next_frame()
        if not self.hwnd or not self.hwnd.exists or canonical_frame(self.frame) is None:
            raise RuntimeError("拉海洛方块需要 16:9 的 Windows PC 客户端。")
        interaction = self.executor.interaction
        stages = self._stage_list()
        reward_open = not stages and self._reward() and self.ocr(.38, .85, .62, .92, match="点击空白处继续")
        settlement_score = self._settlement_score() if not stages and not reward_open else None
        final_score = self._score_result() if not stages and not reward_open and settlement_score is None else None
        active_score = self._score() if not stages and not reward_open and self._event_title() else None
        if active_score and active_score[1] != SCORE_GOAL:
            active_score = None
        resume = not stages and (
            reward_open or settlement_score is not None or final_score is not None or active_score
            or self._reset_prompt() or self._active_badge_board()
        )
        if not stages and not resume:
            stages = self.wait_until(self._stage_list, time_out=5)
        if not stages and not resume:
            raise RuntimeError("请先打开简体中文的「拉海洛方块·逆转」活动关卡列表。")
        if not interaction.clickable():
            if not self.wait_until(interaction.clickable, time_out=3):
                raise RuntimeError("请将鸣潮窗口切到前台后再次启动任务。")
        if resume:
            if reward_open:
                self._dismiss_reward()
            elif settlement_score is not None:
                self._settle_score(settlement_score)
                self._dismiss_reward()
            elif final_score is not None:
                self._finish_score_result(final_score)
                self._dismiss_reward()
            else:
                if not self._reset_prompt() and not self.wait_until(self._ready_board, time_out=15):
                    self.next_frame()
                    self.screenshot("rahai_board_unrecognized")
                    raise ChallengeFailed("无法恢复当前方块挑战。")
                self._play_and_claim(interaction, score_mode=bool(active_score and active_score[1] == SCORE_GOAL))
            stages = self._return_to_list()

        stages = self._first_page(interaction, stages)
        attempted = set()
        failures = []
        cleared = int(bool(resume))
        for _ in range(32):
            for title, status in stages:
                progress = STAGE_PROGRESS.search(status.name)
                if not progress:
                    continue
                completed, total = map(int, progress.groups())
                attempt = (title.name, completed)
                if total not in (1, 2) or completed >= total or attempt in attempted:
                    continue
                attempted.add(attempt)
                try:
                    self._challenge(interaction, title, completed, total)
                    cleared += 1
                except ChallengeFailed as exc:
                    failures.append(title.name)
                    self.log_warning(f"{title.name}：{exc}")
                stages = self._return_to_list()
                break
            else:
                stages, moved = self._scroll_stages(interaction, 1, stages)
                if not moved:
                    self._first_page(interaction, stages)
                    if failures:
                        raise RuntimeError(f"已通关 {cleared} 个难度，未完成：{'、'.join(failures)}")
                    self.log_info(f"已通关 {cleared} 个难度，所有已解锁关卡已检查。", notify=True)
                    return
        raise RuntimeError("扫描关卡列表达到上限。")

    def _read_board(self):
        return read_board(canonical_frame(self.frame))

    def _playable_board(self):
        board = self._read_board()
        return board if board and board.pieces else None

    def _active_badge_board(self):
        return bool(self._playable_board() and len(self._badge_goals()) >= 2)

    def _badge_goals(self):
        rows = {}
        for box in self.ocr(.12, .13, .20, .37):
            ratio = re.fullmatch(r"\s*(\d+)\s*[/／]\s*(\d+)\s*", box.name)
            if not ratio:
                continue
            current, goal = map(int, ratio.groups())
            if not 0 < goal < SCORE_GOAL or not 0 <= current <= goal:
                continue
            y = box.center()[1] / self.height
            for index, center in enumerate((.155, .25, .345)):
                if abs(y - center) < .028:
                    rows[index] = (current, goal)
        return rows

    def _repeat_reward_checks(self):
        frame = canonical_frame(self.frame)
        if frame is None:
            return False
        # Require the actual white tick diagonals on both claimed reward icons.
        return all(
            all(np.count_nonzero(frame[y - 5:y + 6, x + offset - 5:x + offset + 6].min(axis=2) > 210) > 25
                for offset, y in ((-20, 930), (-11, 941), (5, 928), (30, 905)))
            for x in (1464, 1588)
        )

    def _badge_goal_bars_full(self):
        frame = canonical_frame(self.frame)
        if frame is None:
            return False
        # All three end caps light up after the final badge is collected.
        caps = [np.median(frame[y - 4:y + 5, 449:472], axis=(0, 1)) for y in (211, 323, 433)]
        (blue, green, red), (blue2, green2, red2), (blue3, green3, red3) = caps
        return (blue > 170 and green > 160 and red + 40 < min(blue, green)
                and green2 > 170 and green2 > max(blue2, red2) + 30
                and min(blue3, red3) > 170 and green3 + 30 < min(blue3, red3))

    def _cleared_repeat_detail(self, badge_goals_met, stage_name):
        return bool(badge_goals_met and not self._leave_button()
                    and self._stage_details() and (stage_name is None or self._detail_heading() == stage_name)
                    and self._repeat_reward_checks())

    def _score(self):
        texts = self.ocr(x=.09, y=.125, to_x=.235, to_y=.181)
        for box in texts:
            if match := re.search(r"(\d+)\s*[/／]\s*(\d+)", box.name):
                score, goal = map(int, match.groups())
                if goal > 0:
                    return score, goal
            if re.fullmatch(r"\d+", box.name.strip()) and self.ocr(
                .047, .257, .24, .305, match=re.compile(r"9999.*结算"),
            ):
                return int(box.name), SCORE_GOAL
        return None

    def _settlement_score(self):
        for box in self.ocr(.34, .445, .66, .52, match=SCORE_SETTLEMENT):
            if match := SCORE_SETTLEMENT.search(box.name):
                return int(match[1])
        return None

    def _score_result(self):
        if self.ocr(.40, .33, .60, .40, match="挑战结束"):
            for box in self.ocr(.38, .42, .63, .50, match=SCORE_RESULT):
                if match := SCORE_RESULT.search(box.name):
                    return int(match[1])
        return None

    def _settle_score(self, score):
        if score is None or score < SCORE_GOAL:
            raise RuntimeError("积分挑战结算前未确认达到 9999 分。")
        confirm = self.ocr(.60, .59, .73, .67, match=re.compile(r"^确\s*认\s*结\s*算$"))
        if not confirm:
            raise RuntimeError("未找到积分挑战的确认结算按钮。")
        self.click(confirm[0], down_time=.14, after_sleep=.6)
        self._finish_score_result(self.wait_until(self._score_result, time_out=8))

    def _finish_score_result(self, score):
        if score is None or score < SCORE_GOAL:
            raise RuntimeError("未确认积分挑战的最终成绩达到 9999 分。")
        close = self.ocr(.41, .85, .59, .92, match="点击空白区域关闭")
        if not close:
            raise RuntimeError("未找到积分挑战成绩页的关闭提示。")
        self.click(close[0], down_time=.14, after_sleep=.6)
        if not self.wait_until(self._reward, time_out=8):
            raise RuntimeError("积分挑战结算后未确认首通奖励。")
        self.log_info(f"积分挑战已结算，最终积分 {score}。")

    def _reward(self):
        return self.ocr(.36, .216, .64, .29, match=re.compile(r"^获\s*得$"))

    def _dismiss_help(self):
        confirm = self.ocr(.41, .88, .59, .95, match=re.compile(r"确?认$"))
        last_page = not confirm and self.ocr(.38, .90, .62, .96, match="切换至最后一页")
        if not (confirm or last_page) or not self.ocr(.05, .28, .32, .35, match=re.compile(r"模式|方块")):
            return False
        if confirm:
            self.click(confirm[0], after_sleep=.5)
        else:
            self.click(.75, .805, after_sleep=.5)
        return True

    def _ready_board(self):
        # The first score challenge includes a manual and three guided clicks.
        if self._dismiss_help():
            return False

        for region, hint, target in (
            ((.54, .39, .81, .47), "选择右侧方块", (.863, .444)),
            ((.26, .275, .74, .38), r"方\s*块\s*旋\s*转\s*后\s*填\s*入\s*空\s*格", (.50, .49)),
            ((.035, .23, .37, .30), "方块消除后将获得积分", (.16, .16)),
        ):
            if self.ocr(*region, match=re.compile(hint)):
                self.click(*target, after_sleep=.5)
                return False

        return self._playable_board()

    def _board_or_reward(self):
        if self._reward():
            return "reward", None
        if self._reset_prompt():
            return "reset", None
        if not self._dismiss_help() and (board := self._playable_board()):
            return "board", board
        return None

    def _retry_round(self):
        confirm = self.ocr(.60, .59, .71, .67, match=re.compile(r"^确\s*认$"))
        if not confirm:
            raise ChallengeFailed("已出现棋盘重置提示，但无法确认按钮。")
        self.click(confirm[0], down_time=.14, after_sleep=.6)
        board = self.wait_until(self._playable_board, time_out=8)
        if not board:
            raise ChallengeFailed("棋盘重置后未确认新一轮布局。")
        self.log_info("空间不足，已恢复本轮初始棋盘。")
        return board

    def _place(self, interaction, board, move):
        piece = next(p for p in board.pieces if p.slot == move.slot)
        height, width = self.frame.shape[:2]
        reference = canonical_frame(self.frame)

        def point(xy):
            return round(xy[0] * width / WIDTH), round(xy[1] * height / HEIGHT)

        def move_cursor(xy):
            if not interaction.clickable():
                raise RuntimeError("Game lost foreground focus during a drag")
            interaction.move(*point(xy))

        source = piece.pickup
        dx, dy = move.drop
        move_cursor(source)
        self.sleep(.12)
        interaction.mouse_down(*point(source))
        release_at_target = False
        try:
            # Trigger the drag in the tray, but rotate over the board where
            # the game reliably accepts R even for pieces near the tray edge.
            self.sleep(.10)
            move_cursor((source[0] - 16, source[1]))
            self.sleep(.12)
            for i in range(1, 9):
                move_cursor((source[0] + (dx - source[0]) * i / 8, source[1] + (dy - source[1]) * i / 8))
                self.sleep(.025)
            self.sleep(.15)

            def rotate():
                if not interaction.clickable():
                    raise RuntimeError("Game lost foreground focus during a drag")
                interaction.send_key('r', down_time=.08)
                move_cursor((dx + 5, dy))
                self.sleep(.13)

            for _ in range(move.turns):
                rotate()
            half_cell = CELL / 2
            near_center = ((0, 0), (0, -12), (-12, 0), (12, 0), (0, 12))
            tile_anchors = ((-half_cell, 0), (half_cell, 0), (0, -half_cell), (0, half_cell))
            diagonals = ((-half_cell, -half_cell), (-half_cell, half_cell),
                         (half_cell, -half_cell), (half_cell, half_cell))
            # The game can snap around a tile instead of the dragged shape's center.
            # Check both anchors before releasing, including after a missed rotation.
            for attempt in range(4):
                if attempt:
                    rotate()
                offsets = ((0, 0), *tile_anchors) if attempt else (*near_center, *tile_anchors, *diagonals)
                for index, (ox, oy) in enumerate(offsets):
                    move_cursor((dx + ox, dy + oy))
                    self.sleep(.16)
                    frame = canonical_frame(self.next_frame())
                    if interaction.clickable() and preview_matches(frame, board, move):
                        release_at_target = True
                        return True
                    if index == 0 and (correction := drag_correction(frame, reference, move)):
                        cx, cy = dx + ox + correction[0], dy + oy + correction[1]
                        move_cursor((cx, cy))
                        self.sleep(.16)
                        if interaction.clickable() and preview_matches(canonical_frame(self.next_frame()), board, move):
                            release_at_target = True
                            return True
            if not release_at_target:
                self.log_warning(f"Placement preview did not match: slot={move.slot}, turns={move.turns}, "
                                 f"row={move.row}, col={move.col}")
            return release_at_target
        finally:
            try:
                if interaction.clickable() and not release_at_target:
                    interaction.move(*point(source))
            finally:
                # Release through the same backend even after focus loss/cancellation.
                interaction.client.release_all()

    def _play_board(self, interaction, score_mode=False, stage_name=None):
        misses = 0
        stagnant = 0
        rejected = set()
        initial_move = None
        alternate_move = None
        retried = False
        badge_goals_met = False
        for _ in range(160):
            self.next_frame()
            if score_mode and (score := self._score()) and score[1] == SCORE_GOAL and score[0] >= SCORE_GOAL:
                self.click(.942, .06, down_time=.14, after_sleep=.45)
                self._settle_score(self.wait_until(self._settlement_score, time_out=5))
                return
            board = self._playable_board() or self.wait_until(self._playable_board, time_out=2)
            if not board:
                # A mechanics guide can appear late or briefly obscure the board between pages.
                def outcome():
                    if not score_mode and self._cleared_repeat_detail(badge_goals_met, stage_name):
                        return "repeat", None
                    return self._board_or_reward()

                state = self.wait_until(outcome, time_out=10, settle_time=0)
                if not state:
                    raise ChallengeFailed("棋盘消失，未确认通关。")
                kind, board = state
                if kind == "repeat":
                    return True
                if kind == "reward":
                    return
                misses = stagnant = 0
                rejected.clear()
                if kind == "reset":
                    if retried:
                        raise ChallengeFailed("重置后再次耗尽棋盘空间。")
                    board = self._retry_round()
                    badge_goals_met = False
                    retried = True
                    alternate_move = initial_move
            if not interaction.clickable():
                raise RuntimeError("Game lost foreground focus; no further moves were sent.")
            if alternate_move and alternate_move[0] == board:
                rejected.add(alternate_move[1])
            move = choose_move(board, excluded=rejected)
            if move is None and alternate_move and alternate_move[0] == board:
                # If the initial board has a unique legal move, take it again.
                rejected.discard(alternate_move[1])
                move = choose_move(board, excluded=rejected)
            if move is None:
                if not retried and self.wait_until(self._reset_prompt, time_out=2, settle_time=0):
                    self._retry_round()
                    retried = True
                    alternate_move = initial_move
                    misses = stagnant = 0
                    rejected.clear()
                    continue
                raise ChallengeFailed("剩余方块无合法落点。")
            if not self._place(interaction, board, move):
                self.next_frame()
                if self._reward():
                    return
                misses += 1
                if misses == 1 and self._dismiss_help():
                    misses = 0
                    rejected.clear()
                    continue
                rejected.add((move.slot, move.mask))
                if misses >= 3:
                    raise ChallengeFailed("连续三次未能匹配落点预览。")
                self.sleep(.35)
                continue
            misses = 0
            rejected.clear()
            if initial_move is None:
                initial_move = (board, (move.slot, move.mask))
            expected, lines = clear_lines(board.mask | move.mask, board.fixed)
            badge_goals_met = False
            self.log_info(f"Rahai Blocks: slot={move.slot + 1}, rotation={move.turns * 90}, "
                          f"cell=({move.row + 1},{move.col + 1}), lines={lines}")
            badge_settlement = bool(lines and not score_mode)
            self.sleep(.10 if badge_settlement else .95 if lines else .38)
            actual = None
            for _ in range(12 if badge_settlement else 4):
                self.next_frame()
                actual = self._read_board()
                if badge_settlement:
                    if not badge_goals_met and actual and self._badge_goal_bars_full():
                        goals = self._badge_goals()
                        badge_goals_met = len(goals) == 3 and all(current == goal for current, goal in goals.values())
                    elif self._cleared_repeat_detail(badge_goals_met, stage_name):
                        return True
                # Keep reading through the clear animation; its predicted mask
                # can appear before the game updates the badges.
                if actual and actual.mask == expected and actual.fixed == board.fixed and not badge_settlement:
                    break
                self.sleep(.16 if badge_settlement else .23)
            else:
                if lines and self.wait_until(self._reward, time_out=3):
                    return
                if not actual or actual.mask != expected or actual.fixed != board.fixed:
                    self.log_warning(f"Rahai Blocks: expected={expected:#018x}, "
                                     f"actual={hex(actual.mask) if actual else 'unrecognized'}")
            if actual and actual.mask == board.mask and actual.fixed == board.fixed and actual.pieces == board.pieces:
                stagnant += 1
                if stagnant >= 4:
                    raise ChallengeFailed("连续四次落块后棋盘没有变化。")
            elif actual:
                stagnant = 0
        raise ChallengeFailed("达到落块次数上限，未确认通关。")
