import re
import time
import cv2
import numpy as np

import win32api

from ok import find_boxes_by_name, Logger, calculate_color_percentage
from ok import find_color_rectangles, get_mask_in_color_range, is_pure_black
from ok.task.exceptions import TaskDisabledException
from src import text_white_color
from src.Labels import Labels
from src.char.Roccia import Roccia
from src.task.BaseWWTask import BaseWWTask, read_native_combat_vision

logger = Logger.get_logger(__name__)


class CombatCheck(BaseWWTask):

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self._in_combat = False
        self.skip_combat_check = False
        self.boss_lv_template = None
        self.boss_lv_mask = None
        self._in_liberation = False  # return True
        self.has_count_down = False
        self.sleep_check_interval = 0.4
        self.last_out_of_combat_time = 0
        self.boss_lv_box = None
        self.boss_health_box = None
        self.boss_health = None
        self.last_break_check_time = 0
        self.out_of_combat_reason = ""
        self.last_in_realm_not_combat = 0
        self._last_liberation = 0
        self.target_enemy_time_out = 3
        self.switch_char_time_out = 5
        self.combat_end_condition = None
        self.has_lavitator = False
        self.target_enemy_error_notified = False
        self.cds = {
        }
        self.esc_count = 0
        self.can_break = False
        self._cloud_last_health_seen = None
        self._native_last_combat_observation = None

    @property
    def in_liberation(self):
        return self._in_liberation

    @in_liberation.setter
    def in_liberation(self, value):
        self._in_liberation = value
        if value:
            self._last_liberation = time.time()

    def on_combat_check(self):
        return True

    def reset_to_false(self, reason=""):
        self.out_of_combat_reason = reason
        self.do_reset_to_false()
        return False

    def do_reset_to_false(self):
        self._cloud_last_health_seen = None
        self._native_last_combat_observation = None
        self.cds = {}
        self._in_combat = False
        self.boss_lv_mask = None
        self.esc_count = 0
        self.boss_lv_template = None
        self.in_liberation = False  # return True
        self.has_count_down = False
        self.last_out_of_combat_time = 0
        self.boss_lv_box = None
        self.boss_health = None
        self.boss_health_box = None
        self.last_in_realm_not_combat = 0
        self.has_lavitator = False
        self.can_break = False
        self.scene.set_not_in_combat()
        return False

    def check_f_break(self):
        if self.can_break:
            return True
        if self.find_one(Labels.f_break_full, threshold=0.92):
            self.logger.debug('found f_break_full')
            self.can_break = True
            return True
        if not self.can_break and not self._in_liberation and time.time() - self.last_break_check_time > 1:
            self.last_break_check_time = time.time()
            if self.find_one('f_break', box=self.box_of_screen(0.2, 0.2, 0.75,
                                                               0.8, hcenter=True, vcenter=True), target_height=720):
                if not self.is_pick_f():
                    self.can_break = True
                    return True

    def f_break(self):
        if self.can_break or self.check_f_break():
            start = time.time()
            while time.time() - start < 0.5 or (time.time() - start < 5 and (self.can_break or self.check_f_break())):
                self.send_key('f', after_sleep=0.1)
                self.click(after_sleep=0.1)
                self.can_break = False
            return True

    def check_count_down(self):
        count_down_area = self.box_of_screen_scaled(3840, 2160, 1820, 266, 2100,
                                                    340, name="check_count_down", hcenter=True)
        count_down = self.calculate_color_percentage(text_white_color,
                                                     count_down_area)

        if self.has_count_down:
            if count_down < 0.03:
                numbers = self.ocr(box=count_down_area, match=count_down_re)
                if self.debug:
                    self.screenshot(f'count_down disappeared {count_down:.2f}%')
                logger.info(f'count_down disappeared {numbers} {count_down:.2f}%')
                if not numbers:
                    self.has_count_down = False
                    return False
                else:
                    return True
            else:
                return True
        else:
            if count_down > 0.03:
                numbers = self.ocr(box=count_down_area, match=count_down_re)
                if numbers:
                    self.has_count_down = True
                logger.info(f'set count_down to {self.has_count_down}  {numbers} {count_down:.2f}%')
            return self.has_count_down

    @property
    def target_area_box(self):
        return self.box_of_screen(0.1, 0.10, 0.9, 0.9, hcenter=True, name="target_area_box")

    def is_boss(self):
        return self.find_one('boss_break_shield') or self.find_one('boss_break_lock')

    def do_check_in_combat(self, target):
        if self.in_liberation:
            return True
        if self._in_combat:
            if self.scene.in_combat() is not None:
                return self.scene.in_combat()
            native_vision = getattr(self, '_native_vision', {})
            if native_vision.get('shared_combat_vision'):
                if native_vision.get('shared_battle_observation'):
                    frame = read_native_combat_vision(self, 'battle')
                    locked = frame if frame is not None and 'locked' in frame else None
                    health = frame if frame is not None and 'visible' in frame else None
                else:
                    locked = read_native_combat_vision(self, 'target')
                    health = None if locked and locked['locked'] else read_native_combat_vision(self, 'health')
                evidence = locked if locked and locked['locked'] else health
                if evidence and (evidence.get('locked') or evidence.get('visible')):
                    last = self._native_last_combat_observation
                    if last is None or last[0] != evidence['sequence']:
                        self._native_last_combat_observation = evidence['sequence'], time.monotonic()
                    return self.scene.set_in_combat()
                if locked is not None and health is not None:
                    current = self.get_current_char()
                    if current and current.skip_combat_check():
                        return self.scene.set_in_combat()
                    last = self._native_last_combat_observation
                    grace = max(0, min(5, native_vision.get('grace', 3))) if self.is_cloud_game() else .9
                    if last is not None and time.monotonic() - last[1] < grace:
                        return self.scene.set_in_combat()
                    return False  # The host owns re-targeting, results and task recovery.
            if (native_vision.get('desktop', False)
                    and self.combat_end_condition is not None and self.combat_end_condition()):
                return self.reset_to_false(reason='end condition reached')
            self.check_f_break()
            if current_char := self.get_current_char():
                if current_char.skip_combat_check():
                    return self.scene.set_in_combat()
            if not self.on_combat_check():
                self.log_info('on_combat_check failed')
                return self.reset_to_false(reason='on_combat_check failed')
            if self.has_target():
                if self.is_cloud_game() or getattr(self, '_native_vision', {}).get('desktop', False):
                    self._cloud_last_health_seen = time.monotonic()
                self.last_in_realm_not_combat = 0
                return self.scene.set_in_combat()
            capture_card_with_party = (getattr(self, '_native_vision', {}).get('capture_card', False)
                                       and self.in_team()[0])
            if (self.is_streamed_image() or capture_card_with_party) and self.check_health_bar():
                self._cloud_last_health_seen = time.monotonic()
                return self.scene.set_in_combat()
            if self.is_cloud_game() and self._cloud_last_health_seen is not None:
                grace = max(0, min(5, getattr(self, '_native_vision', {}).get('grace', 3)))
                if time.monotonic() - self._cloud_last_health_seen < grace:
                    return self.scene.set_in_combat()
            if self.combat_end_condition is not None and self.combat_end_condition():
                return self.reset_to_false(reason='end condition reached')
            if (getattr(self, '_native_vision', {}).get('desktop', False)
                    and self._cloud_last_health_seen is not None
                    and time.monotonic() - self._cloud_last_health_seen < .9):
                return self.scene.set_in_combat()
            if self.target_enemy(wait=True):
                logger.debug(f'retarget enemy succeeded')
                return self.scene.set_in_combat()
            if self.should_check_monthly_card() and self.handle_monthly_card():
                return self.scene.set_in_combat()
            logger.error('target_enemy failed, try recheck break out of combat')
            return self.reset_to_false(reason='target enemy failed')
        else:
            from src.task.AutoCombatTask import AutoCombatTask
            chars_loaded = self.load_chars()
            has_target = self.has_target()
            if not has_target and target:
                self.log_debug('try target')
                self.middle_click(after_sleep=0.1)
            in_combat = has_target or ((self.config.get('Auto Target') or not isinstance(self,
                                                                                         AutoCombatTask)) and self.check_health_bar())
            if in_combat:
                if not has_target and not self.target_enemy(wait=True):
                    if not self.target_enemy_error_notified:
                        self.target_enemy_error_notified = True
                        self.log_error('Target enemy failed, please disable Nvidia/AMD Filter or Sharpening!',
                                       notify=True)
                    return False
                self.has_lavitator = self.find_one('edge_levitator', threshold=0.65)
                self.log_info(f'enter combat {self.has_lavitator}')
                self._in_combat = chars_loaded or self.load_chars()
                return self._in_combat

    def in_combat(self, target=False):
        from src.task.BaseCombatTask import NotInCombatException
        self.in_sleep_check = True
        try:
            return self.do_check_in_combat(target)
        except (TaskDisabledException, NotInCombatException):
            raise
        except Exception as e:
            logger.error(f'do_check_in_combat:', e)
        finally:
            self.in_sleep_check = False

    def ensure_levitator(self):  # 目前未使用
        if not self.config.get('Check Levitator', True):
            return True
        if levi := self.find_one('edge_levitator', threshold=0.6):
            self.log_debug('edge levitator found {}'.format(levi))
            return True
        if self.has_char(Roccia):
            if self.find_one('levitator_roccia', threshold=0.6):
                return True
        if self.is_open_world_auto_combat():
            return False
        start = time.time()
        self.sleep(0.2)
        if levi := self.find_one('edge_levitator', threshold=0.6):
            self.log_debug('recheck edge levitator found {}'.format(levi))
            return True
        while time.time() - start < 1 and self.in_team()[0]:
            self.send_key_down(self.key_config.get('Wheel Key'))
            self.sleep(0.4)
        if self.in_team()[0]:
            self.log_info('can not open wheel')
            self.send_key_up(self.key_config.get('Wheel Key'))
            self.sleep(0.1)
            return False
        levitator = self.wait_feature('wheel_levitator', threshold=0.65, box=self.box_of_screen(0.27, 0.16, 0.68, 0.76))
        self.sleep(0.1)
        if not levitator:
            self.send_key_up(self.key_config.get('Wheel Key'))
            raise Exception('no levitator tool in the tab wheel!')
        # dualpc: USB HID input does not need the local PostMessage cursor workaround
        remote_input = getattr(self.executor.interaction, 'is_remote', False)
        old = None if remote_input else win32api.GetCursorPos()
        self.move(levitator.x, levitator.y)
        if not remote_input:
            abs_pos = self.executor.interaction.capture.get_abs_cords(levitator.x, levitator.y)
            win32api.SetCursorPos(abs_pos)
        self.sleep(0.1)
        self.send_key_up(self.key_config.get('Wheel Key'))
        self.sleep(0.2)
        if not remote_input:
            win32api.SetCursorPos(old)
        if not self.wait_feature('edge_levitator', threshold=0.6, time_out=1):
            if self.has_char(Roccia):
                if self.find_one('levitator_roccia', threshold=0.6):
                    return True
        self.log_debug(f'ensuring leviator succees {levitator}')
        return self.target_enemy()

    def log_time(self, start, name):
        logger.debug(f'check cost {name} {time.time() - start}')
        return True

    def ocr_lv_text(self):
        lvs = self.ocr(box=self.target_area_box,
                       match=re.compile(r'lv\.\d{1,3}', re.IGNORECASE),
                       target_height=540, name='lv_text')
        return lvs

    def get_target_names(self):
        has_name = 'has_target'
        no_name = 'no_target'
        if self.is_cloud_game():
            has_name += '_cloud'
            no_name += '_cloud'
        elif self.width == 1600:
            has_name += '_169'
            no_name += '_169'
        return has_name, no_name

    def allow_target_box_short_combat_check(self):
        if hasattr(self, 'get_current_char') and (current_char := self.get_current_char(raise_exception=False)):
            return getattr(current_char, 'target_box_short_combat_check', False)
        return False

    def has_target(self, double_check=False):
        shared = read_native_combat_vision(self, 'target')
        if shared is not None:
            return shared['locked']
        if self.is_cloud_game():
            icon = self.find_best_match_in_box(self.box_of_screen(.62, .85, .84, .95),
                                               list(self.get_target_names()), threshold=.6)
            if not icon or self.frame is None:
                return False
            crop = icon.crop_frame(self.frame)
            if crop.size == 0:
                return False
            gold = cv2.inRange(cv2.cvtColor(crop, cv2.COLOR_BGR2HSV), (15, 90, 150), (35, 255, 255))
            return np.count_nonzero(gold) / gold.size >= .02
        threshold = 0.6
        has_name, no_name = self.get_target_names()
        scale = 1.2 if self.is_browser() else 1.1
        best = self.find_best_match_in_box(self.get_box_by_name(has_name).scale(scale), [has_name, no_name],
                                           threshold=threshold)
        if not best:
            best = self.find_best_match_in_box(self.get_box_by_name('box_target_enemy_long'),
                                               [has_name, no_name],
                                               threshold=threshold)
        if not best:
            best = self.find_best_match_in_box(self.get_box_by_name('target_box_long2'), [has_name, no_name],
                                               threshold=threshold)
        if not best and self.allow_target_box_short_combat_check():
            best = self.find_best_match_in_box(self.get_box_by_name('target_box_short'),
                                               [has_name, no_name], threshold=threshold)

        if not best:
            best = self.find_best_match_in_box(self.get_box_by_name(has_name).scale(1.1, 2.0),
                                               [has_name, no_name],
                                               threshold=threshold)
            if (best and best.name == has_name and self.esc_count == 0
                    and not getattr(self, '_native_vision', {}).get('desktop', False)):
                if double_check:
                    logger.error(f'try fix bear echo')
                    self.send_key('esc', after_sleep=2)
                    self.send_key('esc', after_sleep=1.5)
                    self.esc_count = 1
                    return False
                else:
                    self.sleep(1)
                    return self.has_target(double_check=True)
        if best and getattr(self, '_native_vision', {}).get('desktop', False):
            from dualpc.combat import desktop_target_ring_evidence
            feature = self.get_feature_by_name(has_name)
            return (best.confidence >= .75 and feature is not None
                    and desktop_target_ring_evidence(best.crop_frame(self.frame), feature.mat))
        return best and best.name == has_name

    def target_enemy(self, wait=True):
        if not wait:
            self.middle_click()
        else:
            def target_visible():
                return self.has_target() or (
                    (self.is_cloud_game() or (getattr(self, '_native_vision', {}).get('capture_card', False)
                                              and self._in_combat and self.in_team()[0]))
                    and self.check_health_bar())

            if target_visible():
                return True
            else:
                logger.info(f'target lost try retarget {self.target_enemy_time_out}')
                start = time.time()
                while time.time() - start < self.target_enemy_time_out:
                    interval = max(.2, min(2, getattr(self, '_native_vision', {}).get('retarget_interval', .8))) if self.is_cloud_game() else .2
                    self.middle_click(interval=interval)
                    if target_visible():
                        return True
                    self.next_frame()

    def is_cloud_game(self):
        return bool(getattr(self, '_native_vision', {}).get('cloud', False)) or self.is_browser()

    def is_streamed_image(self):
        return bool(getattr(self, '_native_vision', {}).get('streamed', False)) or self.is_cloud_game()

    def has_health_bar(self):
        if getattr(self, '_native_vision', {}).get('desktop', False):
            from dualpc.combat import desktop_health_bar
            return desktop_health_bar(self.frame, relaxed=self.is_streamed_image())
        if self._in_combat:
            min_height = self.height_of_screen(9 / 2160)
            max_height = min_height * 3
            min_width = self.width_of_screen(12 / 3840)
        else:
            min_height = self.height_of_screen(9 / 2160)
            max_height = min_height * 3
            min_width = self.width_of_screen(100 / 3840)

        boxes = find_color_rectangles(self.frame, enemy_health_color_red, min_width, min_height, max_height=max_height)

        if len(boxes) > 0:
            self.draw_boxes('enemy_health_bar_red', boxes, color='blue')
            return True
        else:
            boxes = find_color_rectangles(self.frame, boss_health_color, min_width, min_height * 1.3,
                                          box=self.box_of_screen(1269 / 3840, 58 / 2160, 2533 / 3840, 200 / 2160,
                                                                 hcenter=True, vcenter=True))
            if len(boxes) == 1:
                self.boss_health_box = boxes[0]
                self.boss_health_box.width = 10
                self.boss_health_box.x += 6
                self.boss_health = self.boss_health_box.crop_frame(self.frame)
                self.draw_boxes('boss_health', boxes, color='blue')
                return True
        if self.is_streamed_image():
            boxes = find_color_rectangles(self.frame, enemy_health_color_red, min_width, min_height,
                                           max_height=max_height, threshold=.6)
            if any(box.width >= box.height * 3 for box in boxes):
                return True
            boxes = find_color_rectangles(self.frame, boss_health_color, min_width, min_height * 1.3,
                box=self.box_of_screen(1269 / 3840, 58 / 2160, 2533 / 3840, 200 / 2160,
                                       hcenter=True, vcenter=True), threshold=.85)
            return len(boxes) == 1
        return False

    def check_health_bar(self):
        shared = read_native_combat_vision(self, 'health')
        if shared is not None:
            return shared['visible']
        return self.has_health_bar() or self.is_boss()

    def keep_boss_text_white(self):
        cropped = self.boss_lv_box.crop_frame(self.frame)
        mask, area = get_mask_in_color_range(cropped, boss_white_text_color)
        if area / mask.shape[0] * mask.shape[1] < 0.05:
            mask, area = get_mask_in_color_range(cropped, boss_orange_text_color)
            if area / mask.shape[0] * mask.shape[1] < 0.05:
                mask, area = get_mask_in_color_range(cropped,
                                                     boss_red_text_color)
                if area / mask.shape[0] * mask.shape[1] < 0.05:
                    logger.error(f'keep_boss_text_white cant find text with the correct color')
                    return None, 0
        return cropped, mask


count_down_re = re.compile(r'\d\d')


def keep_only_white(frame):
    frame[frame != 255] = 0
    return frame


target_enemy_color_yellow = {
    'r': (0x84, 0xAD),  # Red range
    'g': (0x84, 0xAF),  # Green range
    'b': (0x20, 0x6F)  # Blue range
}  # 207,75,60

enemy_health_color_red = {
    'r': (174, 225),  # Red range
    'g': (55, 85),  # Green range
    'b': (55, 76)  # Blue range
}  # 207,75,60

enemy_health_color_black = {
    'r': (10, 55),  # Red range
    'g': (28, 50),  # Green range
    'b': (18, 70)  # Blue range
}

boss_white_text_color = {
    'r': (200, 255),  # Red range
    'g': (200, 255),  # Green range
    'b': (200, 255)  # Blue range
}

boss_orange_text_color = {
    'r': (218, 218),  # Red range
    'g': (178, 178),  # Green range
    'b': (68, 68)  # Blue range
}

boss_red_text_color = {
    'r': (200, 230),  # Red range
    'g': (70, 90),  # Green range
    'b': (60, 80)  # Blue range
}

boss_health_color = {
    'r': (245, 255),  # Red range
    'g': (30, 185),  # Green range
    'b': (4, 75)  # Blue range
}

aim_color = {
    'r': (150, 213),  # Red range
    'g': (148, 185),  # Green range
    'b': (22, 62)  # Blue range
}
