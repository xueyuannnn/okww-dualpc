import re
import time
import unicodedata
from dataclasses import dataclass

import cv2

from dualpc.book_navigation import BOOK_WHEEL_POINT
from dualpc.navigation import START_CHALLENGE
from ok import CannotFindException, TaskDisabledException, WaitFailedException
from src.task.BaseCombatTask import NotInCombatException
from src.task.DomainTask import DomainTask
from src.task.NightmareNestTask import NestTarget, NightmareNestTask
from src.task.native_activity import NativeActivity


def compact_text(text):
    return re.sub(r'\s+', '', unicodedata.normalize('NFKC', text))


def parse_quantity(text):
    match = re.fullmatch(r'(\d{1,7})/(\d{1,7})', compact_text(text))
    if match is None or int(match[2]) == 0:
        return None
    return int(match[1]), int(match[2])


@dataclass
class MaterialGoal:
    name: str
    owned: int
    required: int
    material_type: str = ''
    weekly_left: int | None = None

    @property
    def missing(self):
        return max(0, self.required - self.owned)


@dataclass
class MaterialRow:
    material_type: str
    y: float
    quantities: list
    weekly_left: int | None = None


@dataclass
class ClaimTarget:
    character: str
    icon: object


@dataclass
class EchoRow:
    kind: str  # 'tacet' or 'nightmare'
    name: str
    button: object
    defeated: int | None = None
    total: int | None = None

    @property
    def done(self):
        return self.total is not None and self.defeated >= self.total


class CultivationError(RuntimeError):
    pass


class CultivationTask(NativeActivity, DomainTask):
    MATERIALS = ('共鸣者突破材料', '技能升级材料')
    MATERIAL_OPTIONS = {
        '共鸣者突破材料': 'Ascension Materials',
        '技能升级材料': 'Skill Materials',
    }
    TACET_OPTION = 'Echo Set Tacet Suppression'
    NIGHTMARE_OPTION = 'Echo Set Nightmare Nest'
    # On the cropped guide, OCR can read 击 as 未 or 象 as 像.
    DEFEATED_PATTERN = re.compile(r'已[击未]败残[象像]:?(\d+)/(\d+)(?![\d./])')
    ECHO_SCROLLS = 8
    WEEKLY_MATERIAL = '技能升级材料'
    WEEKLY_PATTERN = re.compile(r'本周剩余可收取次数[:：]?(\d+)/\d+')
    CLAIM_COST_PATTERN = re.compile(r'领取奖励需消耗\s*(\d+)\s*点结晶波片')
    COST = 60
    READ_ATTEMPTS = 3
    COMBAT_TIMEOUT = 600

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.name = '养成目标刷取'
        self.description = '按索拉指南中的培养目标刷材料，可继续刷声骸套装及对应聚落。支持简体中文 16:9 画面。'
        self.group_name = 'Daily Activities'
        self.supported_languages = ['zh_CN']
        self.default_config = {
            'Ascension Materials': True,
            'Skill Materials': True,
            self.TACET_OPTION: True,
            self.NIGHTMARE_OPTION: True,
        }
        self.config_description = {
            self.TACET_OPTION: 'Spend Waveplates on the echo set Tacet Suppression once no material row needs them.',
            self.NIGHTMARE_OPTION: 'Clear the echo set Nightmare Nest. Costs no Waveplates.',
        }
        self._combat_deadline = 0
        self._material_claims = 0
        self._claim_limit = None
        self.daily_waveplate_budget = None
        self.goals = []

    def enabled_materials(self):
        return [material_type for material_type in self.MATERIALS
                if self.config.get(self.MATERIAL_OPTIONS[material_type], True)]

    def tacet_enabled(self):
        return self.config.get(self.TACET_OPTION, True)

    def nightmare_enabled(self):
        return self.config.get(self.NIGHTMARE_OPTION, True)

    def pending_materials(self):
        """Material rows that still need Waveplates and can still be claimed this week."""
        pending = []
        for material_type in self.MATERIALS:
            goals = [g for g in self.goals if g.material_type == material_type]
            if not goals or all(g.missing == 0 for g in goals):
                continue
            if self.weekly_left(material_type) == 0:
                continue
            pending.append(material_type)
        return pending

    def material_label(self, material_type):
        return self.tr(self.MATERIAL_OPTIONS[material_type])

    def sleep_check(self):
        if self._combat_deadline and time.monotonic() >= self._combat_deadline:
            raise CultivationError(
                self.tr('Combat exceeded {seconds} seconds. Stopped. Check the team and retry.').format(
                    seconds=self.COMBAT_TIMEOUT))
        super().sleep_check()

    def read_stable(self, reader, label):
        previous = None
        for _ in range(self.READ_ATTEMPTS):
            self.next_frame()
            value = reader()
            if value is not None and value == previous:
                return value
            previous = value
            self.sleep(0.3)
        raise CultivationError(
            self.tr('Failed to read {label}. Stopped. Check the game screen and retry.').format(label=label))

    def open_cultivation(self):
        if self.is_cultivation_page():
            return
        self.openF2Book('gray_book_boss')
        self.click(0.24, 0.17, after_sleep=1)
        if not self.wait_until(self.is_cultivation_page, time_out=5):
            raise CultivationError(
                self.tr('Cultivation target page did not open. Select a cultivation target in the Guidebook.'))

    def page_headers(self):
        return {compact_text(b.name) for b in self.ocr(0.1, 0.12, 0.7, 0.26)}

    def is_cultivation_page(self):
        texts = self.page_headers()
        if '培养目标' not in texts:
            return False
        if {'所需材料', '已完成共鸣者培养', '声骸培养'} & texts:
            return True
        # The echo section sits below the material rows when both are visible.
        echo_section = {compact_text(b.name) for b in self.ocr(0.39, 0.42, 0.94, 0.82)}
        return {'声骸培养', '切换方案'} <= echo_section

    def has_material_rows(self):
        return '所需材料' in self.page_headers()

    def read_current_stamina(self):
        def read():
            current, _, _ = self.get_stamina()
            return current if current >= 0 else None

        stamina = self.read_stable(read, self.tr('Current Waveplates'))
        self.info_set('current_stamina', stamina)
        return stamina

    def read_remaining_stamina(self):
        def read():
            values = []
            for box in self.ocr(0.48, 0.87, 0.75, 0.97):
                if match := re.fullmatch(r'剩余(\d{1,7})', compact_text(box.name)):
                    values.append(int(match[1]))
            return values[0] if len(values) == 1 else None

        stamina = self.read_stable(read, self.tr('Remaining Waveplates on the result screen'))
        self.info_set('current_stamina', stamina)
        return stamina

    def read_target_row(self, material_type):
        page_labels = [(box, compact_text(box.name)) for box in self.ocr(0.36, 0.18, 0.64, 0.75)]
        labels = [box for box, text in page_labels if text == material_type]
        if not labels and self.has_material_rows():
            # The guide omits material rows for completed parts of the
            # selected target. Other recognized material rows anchor the list.
            other_labels = ({'武器与技能素材'} | set(self.MATERIALS)) - {material_type}
            if (any(text == '声骸培养' for _, text in page_labels)
                    and any(text in other_labels for _, text in page_labels)):
                return MaterialRow(material_type, 0, [])
        if len(labels) != 1:
            return None
        y = labels[0].center()[1] / self.height
        row_headers = {'武器与技能素材', '声骸培养', *self.MATERIALS}
        next_row = min((box.y / self.height for box, text in page_labels
                        if text in row_headers and box.y / self.height > y), default=1)
        bottom = min(y + 0.085, next_row)
        quantities = []
        weekly_left = None
        # The title and quota are on the left. Include the entire item icons
        # so a tight crop doesn't miss the small count at their lower edge.
        for box in self.ocr(0.36, max(0, y - 0.035), 0.82, bottom):
            x, center_y = box.center()
            if not y < center_y / self.height < bottom:
                continue
            text = compact_text(box.name)
            if x >= self.width * 0.64 and (value := parse_quantity(text)) is not None:
                quantities.append((box, value))
            elif x < self.width * 0.64 and weekly_left is None and material_type == self.WEEKLY_MATERIAL:
                if match := self.WEEKLY_PATTERN.search(text):
                    weekly_left = int(match[1])
        quantities.sort(key=lambda entry: entry[0].x)
        if not quantities:
            return None
        return MaterialRow(material_type, y, quantities, weekly_left)

    def read_item_detail(self, material_types):
        if isinstance(material_types, str):
            material_types = (material_types,)
        boxes = self.ocr(0.2, 0.08, 0.8, 0.9)
        kinds = [b for b in boxes if compact_text(b.name) in material_types]
        if len(kinds) != 1:
            return None
        kind = kinds[0]
        titles = [b for b in boxes if 0 < kind.y - b.y < self.height * 0.10
                  and abs(b.x - kind.x) < self.width * 0.04]
        owned = []
        for box in boxes:
            if match := re.fullmatch(r'拥有[:：]?(\d{1,7})', compact_text(box.name)):
                owned.append(int(match[1]))
        if not titles or len(owned) != 1:
            return None
        title = max(titles, key=lambda b: b.y)
        return compact_text(title.name), owned[0]

    def close_item_detail(self):
        self.click(0.5, 0.94, after_sleep=0.3)

    def read_goals(self):
        if not self.enabled_materials() or not self.has_material_rows():
            self.log_info(self.tr('No Resonator material rows on the cultivation page'))
            return []
        rows = []
        for material_type in self.enabled_materials():
            def read_row(material_type=material_type):
                row = self.read_target_row(material_type)
                if row is None:
                    return None
                return (tuple(v for _, v in row.quantities), row.weekly_left)

            expected = self.read_stable(
                read_row, self.tr('{material} quantities').format(material=self.material_label(material_type)))
            row = self.read_target_row(material_type)
            if row is None or (tuple(v for _, v in row.quantities), row.weekly_left) != expected:
                raise CultivationError(
                    self.tr('{material} quantities changed. Stopped. Run the task again.').format(
                        material=self.material_label(material_type)))
            if not row.quantities:
                continue
            if material_type == self.WEEKLY_MATERIAL and row.weekly_left is None:
                raise CultivationError(
                    self.tr('Weekly claims left for Skill Materials not recognized. Stopped. Check the cultivation target.'))
            rows.append(row)

        goals = []
        for row in rows:
            for box, (owned, required) in row.quantities:
                self.click(box, after_sleep=0.4)
                try:
                    name, actual = self.read_stable(
                        lambda: self.read_item_detail((row.material_type,)), self.tr('Material details'))
                finally:
                    self.close_item_detail()
                if actual != owned or any(g.name == name for g in goals):
                    raise CultivationError(
                        self.tr('Material inventory does not match the cultivation page. Stopped. Check the cultivation target.'))
                goals.append(MaterialGoal(name, actual, required,
                                          row.material_type, row.weekly_left))
        self.report_goals(goals)
        return goals

    def report_goals(self, goals):
        for goal in goals:
            state = self.tr('Met') if goal.missing == 0 else self.tr('{count} missing').format(count=goal.missing)
            if goal.weekly_left is not None:
                state += self.tr(', {count} weekly claims left').format(count=goal.weekly_left)
            self.info_set(goal.name, self.tr('{owned}/{required}, {state}').format(
                owned=goal.owned, required=goal.required, state=state))
            self.log_info(self.tr('Material: {name}, owned {owned}, required {required}, {state}').format(
                name=goal.name, owned=goal.owned, required=goal.required, state=state))

    def weekly_left(self, material_type):
        if material_type != self.WEEKLY_MATERIAL:
            return None
        values = [g.weekly_left for g in self.goals
                  if g.material_type == material_type and g.weekly_left is not None]
        return min(values) if values else 0

    def find_material_challenge(self, row):
        buttons = [box for box in self.ocr(.82, row.y - .05, .96, row.y + .05)
                   if compact_text(box.name) in {'直接挑战', '直接挑戰', '单人挑战', '單人挑戰'}
                   and abs(box.center()[1] / self.height - row.y) < .05]
        return buttons[0] if len(buttons) == 1 else None

    def challenge_screen(self, allow_details):
        if start := self.find_one('team_start_challenge'):
            return 'team', start
        footer = self.ocr(.62, .87, .94, .96, threshold=.7)
        starts = [box for box in footer if .76 <= box.center()[0] / self.width <= .94
                  and START_CHALLENGE.fullmatch(compact_text(box.name))]
        quick_team = [box for box in footer if .62 <= box.center()[0] / self.width < .76
                      and compact_text(box.name) in {'快速编队', '快速編隊'}]
        if len(starts) == len(quick_team) == 1:
            if abs(starts[0].center()[1] - quick_team[0].center()[1]) <= .035 * self.height:
                return 'team', starts[0]

        if allow_details:
            solo = [box for box in footer if .72 <= box.center()[0] / self.width <= .94
                    and compact_text(box.name) in {'单人挑战', '單人挑戰'}]
            if len(solo) == 1 and any(compact_text(box.name) in {'奖励预览', '獎勵預覽'}
                                      for box in self.ocr(.62, .64, .80, .71, threshold=.7)):
                return 'details', solo[0]
        return None

    def start_selected_challenge(self):
        entry = self.wait_until(lambda: self.challenge_screen(allow_details=True), time_out=10)
        if entry is None:
            raise CultivationError('未确认副本详情或编队页面的挑战按钮。')
        page, button = entry
        if page == 'details':
            self.click(button, after_sleep=1)
            entry = self.wait_until(lambda: self.challenge_screen(allow_details=False), time_out=20)
            if entry is None:
                raise CultivationError(self.tr('Team page did not open. Stopped. Check the selected challenge.'))
            button = entry[1]
        self.click(button, after_sleep=1)
        self.wait_click_skip_dialog_confirm()
        self.wait_in_team_and_world(time_out=self.teleport_timeout)

    def enter_challenge(self, material_type):
        row = self.read_target_row(material_type)
        if row is None or not row.quantities:
            raise CultivationError(
                self.tr('{material} row is missing. Stopped. Check the cultivation target.').format(
                    material=self.material_label(material_type)))
        button = self.find_material_challenge(row)
        if button is None:
            raise CultivationError('未确认本行的挑战按钮，请检查培养目标。')
        self.click(button, after_sleep=1)
        self.start_selected_challenge()

    def fight(self):
        self._combat_deadline = time.monotonic() + self.COMBAT_TIMEOUT
        try:
            channel = getattr(self.executor.interaction, 'native_channel', None)
            if channel is None:
                self.combat_once(wait_combat_time=30, target=True)
            elif not channel.request('script_builtin', task='CultivationTask')['handled']:
                raise NotInCombatException('未确认副本战斗完成。')
        finally:
            self._combat_deadline = 0
            self.reset_to_false('cultivation combat ended')

    def collect_optional_echo(self):
        try:
            if self.pick_echo():
                return
            # 残像聚落的找声骸方法：先向前找，再转向扫描。
            if self.walk_find_echo(time_out=5, backward_time=2.5):
                return
            self.yolo_find_echo(turn=True, use_color=False, time_out=30)
        except TaskDisabledException:
            raise
        except Exception as error:
            self.log_warning(
                self.tr('Echo pickup incomplete, continuing to claim materials: {error}').format(error=error))
        finally:
            for key in ('w', 'a', 's', 'd'):
                self.send_key_up(key)

    def result_buttons(self):
        buttons = {compact_text(b.name): b for b in self.ocr(0.25, 0.78, 0.76, 0.90)}
        if '退出副本' in buttons and '重新挑战' in buttons:
            return buttons
        return None

    def read_claim_cost(self):
        for box in self.ocr(0.25, 0.4, 0.75, 0.55, match=self.CLAIM_COST_PATTERN):
            if match := self.CLAIM_COST_PATTERN.search(box.name):
                return int(match[1])
        return None

    def has_claim_stamina(self):
        # 部分培养目标副本的领奖弹窗没有 claim_stamina_sign，改认弹窗文字。
        return not self.in_team()[0] and (self.find_one('claim_stamina_sign') or
                                          self.read_claim_cost() is not None)

    def confirm_single_claim(self):
        self.sleep(1)
        claim_cost = self.read_claim_cost()
        if claim_cost is None:
            single = self.ocr(.26, .50, .51, .69, match=re.compile(r'单倍|1\s*倍'))
            double = self.ocr(.50, .50, .76, .69, match=re.compile(r'双倍|2\s*倍'))
            if len(single) != 1 or not double:
                raise CultivationError('未确认单倍领取按钮，停止领取。')
            self.click(single[0], after_sleep=1)
        elif claim_cost == self.COST:
            self.click_dialog_right_button()
        else:
            raise CultivationError(
                self.tr('Claim costs {cost} Waveplates, expected {expected}. Stopped.').format(
                    cost=claim_cost, expected=self.COST))

    def claim_reward(self):
        for _ in range(2):
            if self.has_claim_stamina():
                break
            try:
                self.walk_to_treasure()
            except WaitFailedException as error:
                raise CultivationError(
                    self.tr('Reward chest not found. Stopped. Make sure the battle has ended.')) from error
            self.pick_f(handle_claim=False)
            if self.wait_until(self.has_claim_stamina, time_out=3):
                break
        if not self.has_claim_stamina():
            raise CultivationError(self.tr('Claim dialog did not open. Stopped. Check the reward chest.'))
        before = self.read_current_stamina()
        if before < self.COST:
            self.send_key('esc', after_sleep=0.5)
            raise CultivationError(self.tr('Waveplates below {cost}. Claim cancelled.').format(cost=self.COST))
        self.confirm_single_claim()
        # 确认后只等待领取结果，避免延迟到账时重复扣费。
        if not self.wait_until(self.result_buttons, time_out=15):
            raise CultivationError(
                self.tr('Claim result not confirmed. Stopped. Check the rewards before running again.'))
        return before

    def cultivation_character(self):
        boxes = self.ocr(.14, .13, .27, .22)
        labels = [box for box in boxes if compact_text(box.name) == '培养目标']
        if len(labels) != 1:
            return None
        names = [compact_text(box.name) for box in boxes if box.y > labels[0].y
                 and re.fullmatch(r'[\u3400-\u9fff·]{2,10}', compact_text(box.name))]
        return names[0] if len(names) == 1 else None

    def claim_icon(self, x, y, offset_x, offset_y, radius):
        height = self.height
        x -= round(offset_x * height)
        y -= round(offset_y * height)
        radius = round(radius * height)
        frame = self.frame
        if (frame is None or x < radius or y < radius
                or x + radius > frame.shape[1] or y + radius > frame.shape[0]):
            return None
        return cv2.resize(frame[y-radius:y+radius, x-radius:x+radius], (64, 64), interpolation=cv2.INTER_AREA)

    def remember_claim_target(self, material_type):
        # A single named goal can be linked unambiguously to a single on-screen icon.
        goals = [goal for goal in self.goals if goal.material_type == material_type]
        if len(goals) != 1:
            return None
        character = self.cultivation_character()
        row = self.read_target_row(material_type)
        if not character or row is None or len(row.quantities) != 1:
            return None
        box, quantity = row.quantities[0]
        goal = goals[0]
        if quantity != (goal.owned, goal.required) or row.weekly_left != goal.weekly_left:
            return None
        icon = self.claim_icon(*box.center(), .028, .041, .0315)
        return ClaimTarget(character, icon) if icon is not None else None

    def matching_claim_quantity(self, target):
        if target is None:
            return None
        matches = []
        for box in self.ocr(.22, .53, .78, .605):
            quantity = re.fullmatch(r'[xX×]([1-9]\d{0,6})', compact_text(box.name))
            if quantity is None:
                continue
            # Counts are right-aligned below icons, so use their right edge across digit lengths.
            icon = self.claim_icon(box.x + box.width, box.center()[1], .063, .056, .0454)
            if icon is not None:
                score = float(cv2.matchTemplate(icon, target.icon, cv2.TM_CCOEFF_NORMED)[0, 0])
                matches.append((score, int(quantity[1])))
        matches.sort(reverse=True)
        if not matches or matches[0][0] < .60 or (len(matches) > 1 and matches[0][0] - matches[1][0] < .15):
            return None
        return matches[0][1]

    def confirms_hidden_material(self, material_type, character):
        headers = self.page_headers()
        if not self.is_cultivation_page() or self.cultivation_character() != character:
            return None
        if '已完成共鸣者培养' in headers:
            return True
        if '所需材料' not in headers:
            return None
        row = self.read_target_row(material_type)
        return True if row is not None and not row.quantities else None

    def verify_material_claim(self, material_type, before, target=None):
        # 结算物品可以高亮但不一定弹出库存，回培养目标核对已到账的实际数量。
        self.screenshot('cultivation_reward_result')
        try:
            remaining = self.read_remaining_stamina()
        except CultivationError:
            self.log_warning('结算页剩余体力未识别，将在培养目标页核对。')
            remaining = None
        quantity = self.matching_claim_quantity(target)
        self.leave_challenge()
        self.open_cultivation()
        if remaining is None:
            remaining = self.read_current_stamina()
        if not before - self.COST <= remaining <= before - self.COST + 1:
            raise CultivationError(
                self.tr('Remaining Waveplates after the claim not confirmed. Stopped. Check the rewards.'))

        goals = self.read_goals()
        previous = {g.name: g for g in self.goals if g.material_type == material_type}
        current = {g.name: g for g in goals if g.material_type == material_type}
        if not current and len(previous) == 1 and quantity is not None:
            goal, = previous.values()
            if 0 < goal.missing <= quantity:
                self.read_stable(lambda: self.confirms_hidden_material(material_type, target.character),
                                 '领取后原培养目标的达成状态')
                self.goals = goals
                self.info_set(goal.name, '已达标')
                self.log_info(f'已核对培养目标「{goal.name}」：结算获得 {quantity} 个，指南已隐藏该行。')
                return remaining
        if not current or previous.keys() != current.keys() or any(
                current[name].required != goal.required for name, goal in previous.items()):
            raise CultivationError('领取后无法核对原培养目标，请在指南中检查材料。')
        if material_type == self.WEEKLY_MATERIAL and any(
                goal.weekly_left is None or current[name].weekly_left != goal.weekly_left - 1
                for name, goal in previous.items()):
            raise CultivationError('领取后未确认培养目标的本周可收取次数已减少一次。')
        if any(current[name].owned < goal.owned for name, goal in previous.items()):
            raise CultivationError(
                self.tr('Reward inventory is lower than before the claim. Stopped. Check the materials.'))
        if not any(current[name].owned > goal.owned for name, goal in previous.items() if goal.missing):
            raise CultivationError(
                self.tr('Target materials did not increase after the claim. Stopped. Check the rewards.'))
        self.goals = goals
        self.log_info('已在培养目标页核对领取后的材料库存。')
        return remaining

    def restart_challenge(self):
        buttons = self.result_buttons()
        if buttons is None:
            raise CultivationError(self.tr('Result screen closed before restarting. Stopped.'))
        self.click(buttons['重新挑战'], after_sleep=1)
        self.wait_click_skip_dialog_confirm()
        self.wait_in_team_and_world(time_out=self.teleport_timeout)

    def leave_challenge(self):
        if buttons := self.result_buttons():
            self.click(buttons['退出副本'], after_sleep=1)
            if not self.wait_until(self.in_world, time_out=self.teleport_timeout):
                raise CultivationError(self.tr('Leaving the challenge timed out. Return to the open world manually.'))
        else:
            self.make_sure_in_world()

    def farm(self, stamina):
        # 上限只限制消耗；完成状态始终以领取后的实际库存为准。
        max_claims = stamina // self.COST
        if self._claim_limit is not None:
            max_claims = min(max_claims, self._claim_limit)
        pending = self.pending_materials()
        for material_type in self.MATERIALS:
            if material_type not in pending and self.weekly_left(material_type) == 0 and any(
                    g.missing for g in self.goals if g.material_type == material_type):
                self.log_info(self.tr('{material} has 0 weekly claims left, skipped').format(
                    material=self.material_label(material_type)))
        if not pending:
            if all(g.missing == 0 for g in self.goals):
                self.info_set(self.tr('Stop Reason'), self.tr('Cultivation materials meet the target'))
            else:
                self.info_set(self.tr('Stop Reason'), self.tr('Skill Materials have 0 weekly claims left'))
            return
        weekly_exhausted = False
        for material_type in pending:
            if material_type not in self.pending_materials():
                continue
            if max_claims <= 0:
                self.info_set(self.tr('Stop Reason'), self.tr('Waveplate budget from the task start is used up'))
                return
            while True:
                for attempt in range(2):
                    target = self.remember_claim_target(material_type)
                    self.enter_challenge(material_type)
                    try:
                        self.fight()
                        break
                    except (NotInCombatException, CannotFindException, WaitFailedException) as error:
                        self.log_warning(self.tr('Challenge not completed, attempt {attempt}: {error}').format(
                            attempt=attempt + 1, error=error))
                        if attempt == 1:
                            raise CultivationError(
                                self.tr('Challenge failed 2 times in a row. Stopped. Check the team.')) from error
                        self.make_sure_in_world()
                        self.open_cultivation()
                        current = self.read_goals()
                        if [(g.name, g.required, g.owned, g.material_type, g.weekly_left)
                            for g in current] != [
                                (g.name, g.required, g.owned, g.material_type, g.weekly_left)
                                for g in self.goals]:
                            raise CultivationError(
                                self.tr('Cultivation target or inventory changed after a failed challenge. Stopped.'))
                        self.goals = current
                        if self.read_current_stamina() < self.COST:
                            self.info_set(self.tr('Stop Reason'), self.tr('Waveplates below {cost}').format(cost=self.COST))
                            return
                self.collect_optional_echo()
                before = self.claim_reward()
                remaining = self.verify_material_claim(material_type, before, target)
                self.info_incr('used stamina', self.COST)
                self._material_claims += 1
                max_claims -= 1
                if all(g.missing == 0 for g in self.goals
                       if g.material_type == material_type):
                    if all(g.missing == 0 for g in self.goals):
                        self.info_set(self.tr('Stop Reason'), self.tr('Cultivation materials meet the target'))
                        return
                    break
                if remaining < self.COST:
                    self.info_set(self.tr('Stop Reason'), self.tr('Waveplates below {cost}').format(cost=self.COST))
                    return
                if max_claims <= 0:
                    self.info_set(self.tr('Stop Reason'), self.tr('Waveplate budget from the task start is used up'))
                    return
                if self.weekly_left(material_type) == 0:
                    weekly_exhausted = True
                    self.log_info(self.tr('{material} weekly claims used up, row finished').format(
                        material=self.material_label(material_type)))
                    break
        if weekly_exhausted and any(g.missing for g in self.goals):
            self.info_set(self.tr('Stop Reason'), self.tr('Skill Materials have 0 weekly claims left'))

    # ---- Echo set rows (声骸培养): Tacet Suppression and Nightmare Nest ----

    def parse_echo_rows(self, boxes):
        right = [b for b in boxes if b.x > self.width * 0.35]
        buttons = [b for b in right if compact_text(b.name) == '直接挑战']
        rows = []
        for label in right:
            text = compact_text(label.name)
            if text.endswith('无音区'):
                kind = 'tacet'
            elif text.endswith('聚落') and not text.startswith('产出'):
                kind = 'nightmare'  # OCR may read 梦魇 as 梦魔, so match the suffix only
            else:
                continue
            cy = label.center()[1]
            near = [b for b in buttons if abs(b.center()[1] - cy) < self.height * 0.06]
            if not near:
                continue
            row = EchoRow(kind, text, min(near, key=lambda b: abs(b.center()[1] - cy)))
            if kind == 'nightmare':
                counts = set()
                for box in right:
                    if 0 < box.y - label.y < self.height * 0.08:
                        if match := self.DEFEATED_PATTERN.search(compact_text(box.name)):
                            defeated, total = int(match[1]), int(match[2])
                            if total > 0 and 0 <= defeated <= total:
                                counts.add((defeated, total))
                if len(counts) == 1:
                    row.defeated, row.total = counts.pop()
            rows.append(row)
        return rows

    def find_echo_row(self, kind):
        """Open the cultivation page and return the first echo row of this kind, scrolling down if needed."""
        self.open_cultivation()

        def visible_rows():
            self.next_frame()
            return [r for r in self.parse_echo_rows(self.ocr(0.35, 0.12, 0.99, 0.95)) if r.kind == kind]

        for attempt in range(self.ECHO_SCROLLS + 1):
            rows = visible_rows()
            if rows:
                row = rows[0]
                for _ in range(self.READ_ATTEMPTS - 1):
                    if kind != 'nightmare' or row.total is not None:
                        break
                    self.sleep(.3)
                    row = next((visible for visible in visible_rows() if visible.name == row.name), row)
                return row
            if attempt < self.ECHO_SCROLLS:
                # The rewards strip consumes the mouse wheel horizontally.
                self.scroll_relative(*BOOK_WHEEL_POINT, -2)
                self.sleep(.65)
        return None

    def enter_echo_row(self, target):
        # The stamina reading leaves the guide at the previously verified row.
        # Recheck there, since reopening the guide would reset its scroll position.
        self.next_frame()
        boxes = self.ocr(.35, .12, .99, .95)
        labels = [box for box in boxes if compact_text(box.name) == target.name]
        if len(labels) != 1:
            raise CultivationError(self.tr('Echo set row disappeared. Stopped. Check the cultivation target.'))
        row_y = labels[0].center()[1]
        buttons = [box for box in boxes if compact_text(box.name) == '直接挑战'
                   and .82 <= box.center()[0] / self.width <= .96
                   and abs(box.center()[1] - row_y) <= .035 * self.height
                   and abs(box.center()[1] - target.button.center()[1]) <= .035 * self.height]
        if len(buttons) != 1:
            raise CultivationError('未确认同一声骸套装的挑战按钮。')
        self.click(buttons[0], after_sleep=1)
        self.start_selected_challenge()

    def farm_nightmare_row(self):
        row = self.find_echo_row('nightmare')
        if row is None:
            self.log_info(self.tr('No echo set Nightmare Nest on the cultivation page'))
            return False
        if row.done:
            self.log_info(self.tr('{name} already cleared ({defeated}/{total})').format(
                name=row.name, defeated=row.defeated, total=row.total))
            return False
        if row.total is None or not 0 <= row.defeated < row.total:
            raise CultivationError('未确认养成聚落的击败进度。')
        self.log_info(self.tr('Farm echo set Nightmare Nest {name} ({defeated}/{total})').format(
            name=row.name, defeated=row.defeated, total=row.total))
        channel = getattr(self.executor.interaction, 'native_channel', None)
        if channel is not None:
            x, y = row.button.center()
            result = channel.request('script_builtin', task='CultivationNightmareNest',
                                     x=x / self.width, y=y / self.height, name=row.name)
            if not result['handled']:
                raise CultivationError('未确认原生聚落战斗已执行。')
        else:
            nightmare = self.get_task_by_class(NightmareNestTask)
            nightmare._capture_mode = False
            nightmare._capture_success = False
            nightmare.combat_nest(NestTarget(row.button, f'cultivation:{row.name}'))
        self.ensure_main(time_out=60)
        after = self.find_echo_row('nightmare')
        if after is None or after.name != row.name or after.total != row.total or not after.done:
            raise CultivationError('未确认养成聚落已清理。')
        self.info_set('养成聚落', f'{after.defeated}/{after.total}')
        self.ensure_main(time_out=30)
        return True

    def farm_tacet_row(self, claim_limit=None):
        row = self.find_echo_row('tacet')
        if row is None:
            self.ensure_main(time_out=30)
            return 0

        claims = self.read_current_stamina() // self.COST
        if claim_limit is not None:
            claims = min(claims, claim_limit)
        if claims <= 0:
            return 0
        self.enter_echo_row(row)
        spent = 0
        for index in range(claims):
            self.fight()
            before = self.claim_reward()
            remaining = self.read_remaining_stamina()
            if not before - self.COST <= remaining <= before - self.COST + 1:
                raise CultivationError('未确认单倍领取后剩余的结晶波片。')
            spent += self.COST
            self.info_incr('used stamina', self.COST)
            if remaining < self.COST or index + 1 == claims:
                break
            self.restart_challenge()
        self.leave_challenge()
        return spent

    def farm_materials(self):
        """Spend Waveplates on unmet Ascension/Skill rows. Returns Waveplates spent."""
        self._material_claims = 0
        self.open_cultivation()
        self.goals = self.read_goals()
        if not self.pending_materials():
            if self.goals and all(g.missing == 0 for g in self.goals):
                self.info_set(self.tr('Stop Reason'), self.tr('Cultivation materials meet the target'))
            self.ensure_main(time_out=30)
            return 0
        stamina = self.read_current_stamina()
        if stamina < self.COST:
            self.info_set(self.tr('Stop Reason'), self.tr('Waveplates below {cost}').format(cost=self.COST))
            self.ensure_main(time_out=30)
            return 0
        self.farm(stamina)
        self.leave_challenge()
        return self._material_claims * self.COST

    def farm_cultivation(self, claim_limit=None, allow_nightmare=True):
        """Farm material rows, then Tacet, then the selected free Nightmare Nest.

        Returns Waveplates spent. Raises after leaving any challenge when a step fails.
        """
        self._combat_deadline = 0
        self._claim_limit = claim_limit
        self.goals = []
        try:
            if self.game_lang != 'zh_CN' or not self.height or abs(self.width / self.height - 16 / 9) > 0.01:
                raise CultivationError(
                    self.tr('This task supports Simplified Chinese and 16:9 only. Adjust and retry.'))
            self.make_sure_in_world()
            if not (self.enabled_materials() or self.tacet_enabled() or self.nightmare_enabled()):
                self.info_set(self.tr('Stop Reason'), self.tr('No material row enabled'))
                return 0
            spent = 0
            if self.enabled_materials():
                spent += self.farm_materials()
            # Tacet only gets Waveplates once no material row can use them.
            remaining_claims = None if claim_limit is None else max(0, claim_limit - spent // self.COST)
            if self.tacet_enabled() and remaining_claims != 0 and not self.pending_materials():
                spent += self.farm_tacet_row(remaining_claims)
            if allow_nightmare and self.nightmare_enabled():
                self.farm_nightmare_row()
            return spent
        except TaskDisabledException:
            raise
        except Exception as error:
            self._combat_deadline = 0
            self.reset_to_false('cultivation failed')
            self.info_set(self.tr('Stop Reason'), str(error))
            self.screenshot('cultivation_failed')
            try:
                self.leave_challenge()
            except TaskDisabledException:
                raise
            except Exception as exit_error:
                self.log_warning(self.tr('Failed to return to the open world. Exit manually: {error}').format(
                    error=exit_error))
            raise
        finally:
            self._combat_deadline = 0

    def run(self):
        self.info_set('used stamina', 0)
        super().run()
        budget = self.daily_waveplate_budget
        return self.farm_cultivation(claim_limit=budget // self.COST if budget is not None else None,
                                     allow_nightmare=budget is None)
