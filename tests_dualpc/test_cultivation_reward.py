import json
import os
from pathlib import Path
import subprocess
from unittest.mock import Mock

import cv2
import numpy as np
from ok import Box
import pytest

from src.task.CultivationTask import ClaimTarget, CultivationError, CultivationTask, MaterialGoal


TARGET = '鸢尾盛开之日'
SKILL = CultivationTask.WEEKLY_MATERIAL


class ScreenTask(CultivationTask):
    width = 1920
    height = 1080
    frame = None


def cultivation_task():
    task = object.__new__(ScreenTask)
    task.goals = [MaterialGoal(TARGET, 0, 5, SKILL, 3)]
    for name in ('log_info', 'log_warning', 'info_set', 'info_incr', 'screenshot', 'next_frame',
                 'sleep', 'click', 'send_key', 'leave_challenge', 'open_cultivation', 'read_current_stamina'):
        setattr(task, name, Mock())
    task.tr = lambda value: value
    task.remember_claim_target = Mock(return_value=None)
    return task


@pytest.mark.parametrize(('goals', 'message'), [
    ([], '原培养目标'),
    ([MaterialGoal('其他材料', 3, 5, SKILL, 2)], '原培养目标'),
    ([MaterialGoal(TARGET, 3, 6, SKILL, 2)], '原培养目标'),
    ([MaterialGoal(TARGET, 3, 5, SKILL, 3)], '可收取次数'),
    ([MaterialGoal(TARGET, 3, 5, SKILL, None)], '可收取次数'),
    ([MaterialGoal(TARGET, 0, 5, SKILL, 2)], 'did not increase'),
])
def test_paid_claim_requires_the_same_target_with_inventory_and_quota_change(goals, message):
    task = cultivation_task()
    task.read_remaining_stamina = Mock(return_value=236)
    task.read_goals = Mock(return_value=goals)

    with pytest.raises(CultivationError, match=message):
        task.verify_material_claim(SKILL, 296)

    assert task.goals == [MaterialGoal(TARGET, 0, 5, SKILL, 3)]
    task.leave_challenge.assert_called_once_with()
    task.click.assert_not_called()


@pytest.mark.parametrize('accepted', [True, False])
def test_missing_result_stamina_is_checked_in_the_guide(accepted):
    task = cultivation_task()
    task.read_remaining_stamina = Mock(side_effect=CultivationError('missing'))
    task.read_current_stamina.return_value = 237 if accepted else 176
    task.read_goals = Mock(return_value=[MaterialGoal(TARGET, 5, 5, SKILL, 2)])

    if accepted:
        assert task.verify_material_claim(SKILL, 296) == 237
        assert task.goals[0].missing == 0
    else:
        with pytest.raises(CultivationError, match='Remaining Waveplates'):
            task.verify_material_claim(SKILL, 296)
        task.read_goals.assert_not_called()
    task.read_current_stamina.assert_called_once_with()
    task.screenshot.assert_called_once_with('cultivation_reward_result')


@pytest.mark.parametrize('stop_after_claim', [True, False])
def test_next_claim_needs_a_verified_target_from_a_new_challenge(stop_after_claim):
    task = cultivation_task()
    task._claim_limit = None
    task._material_claims = 0
    task.enter_challenge = Mock()
    task.fight = Mock()
    task.collect_optional_echo = Mock()
    task.claim_reward = Mock(side_effect=[296, 236])
    task.read_remaining_stamina = Mock(side_effect=[236, 176])
    task.read_goals = Mock(side_effect=[
        [MaterialGoal(TARGET, 3, 5, SKILL, 3 if stop_after_claim else 2)],
        [MaterialGoal(TARGET, 6, 5, SKILL, 1)],
    ])

    if stop_after_claim:
        with pytest.raises(CultivationError, match='可收取次数'):
            task.farm(296)
    else:
        task.farm(296)

    expected_claims = 1 if stop_after_claim else 2
    assert task.claim_reward.call_count == task.enter_challenge.call_count == expected_claims
    assert task._material_claims == (0 if stop_after_claim else expected_claims)
    task.click.assert_not_called()


@pytest.fixture
def replay_runtime(tmp_path):
    replay = os.getenv('OKWW_CULTIVATION_REWARD_REPLAY')
    runtime = os.getenv('OKWW_NATIVE_REPLAY_ROOT')
    if not replay or not runtime:
        pytest.skip('Set the cultivation replay and installed runtime paths')

    replay, runtime = Path(replay), Path(runtime)
    task = cultivation_task()
    task.enabled_materials = Mock(return_value=[SKILL])

    def show(path):
        frame = cv2.imdecode(np.fromfile(replay / path, dtype=np.uint8), cv2.IMREAD_COLOR)
        assert frame.shape[:2] == (1080, 1920)
        task.frame = frame

    def ocr(x, y, to_x, to_y):
        left, top, right, bottom = (round(f * d) for f, d in zip(
            (x, y, to_x, to_y), (1920, 1080, 1920, 1080)))
        crop = tmp_path / 'crop.png'
        ok, encoded = cv2.imencode('.png', task.frame[top:bottom, left:right])
        assert ok
        crop.write_bytes(encoded.tobytes())
        reply = subprocess.run(
            [str(runtime / 'native_runtime_check.exe'), '--root', str(runtime),
             '--models', str(runtime / 'assets/ocr/ppocrv6-small'), '--image', str(crop)],
            cwd=runtime, capture_output=True, check=True, encoding='utf-8', timeout=30)
        result = json.loads(reply.stdout)
        assert result['ok'] and not result['hardware_input_sent']
        return [Box(left + a, top + b, w, h, name=line['text'])
                for line in result['lines'] for a, b, w, h in [line['box']]]

    task.ocr = Mock(side_effect=ocr)
    return task, show


def test_recorded_settlement_and_guide_confirm_the_paid_skill_material(replay_runtime):
    task, show = replay_runtime
    settlement = ('profile-dec02-qa-cultivation-dxgi-team-start/screenshots/'
                  '15-17-13.341_cultivation_failed_original.png')
    guide = 'dec02-qa-first-cultivation-reward-verified/capture-frame.png'
    show(settlement)
    task.open_cultivation.side_effect = lambda: show(guide)
    task.has_material_rows = Mock(return_value=True)

    def read_detail(material_types):
        # The guide replay shows the row. Only the subsequent tooltip is simulated.
        assert material_types == (SKILL,)
        assert task.click.call_args.args[0].name.strip() == '3/5'
        return TARGET, 3

    task.read_item_detail = Mock(side_effect=read_detail)
    assert task.result_buttons().keys() == {'退出副本', '重新挑战'}
    assert task.verify_material_claim(SKILL, 296) == 236
    assert task.goals == [MaterialGoal(TARGET, 3, 5, SKILL, 2)]
    task.read_current_stamina.assert_not_called()


def test_recorded_sufficient_reward_confirms_same_hidden_skill_row(replay_runtime):
    task, show = replay_runtime
    witness = 'dec02-qa-cultivation-card-team-start-witness/capture-samples-QhvVME/'
    settlement = ('profile-dec02-qa-cultivation-card-team-start/screenshots/'
                  '15-50-53.207_cultivation_reward_result_original.png')
    pre_claim = witness + 'frame-012152ms-seq-714.jpg'
    guide = witness + 'frame-105953ms-seq-5979.jpg'
    task.goals = [MaterialGoal(TARGET, 3, 5, SKILL, 2)]
    show(pre_claim)
    target = CultivationTask.remember_claim_target(task, SKILL)
    assert target.character == '千咲'

    show(settlement)
    assert task.matching_claim_quantity(target) == 3
    wrong_icon = ClaimTarget(target.character, np.flip(target.icon, (0, 1)).copy())
    assert task.matching_claim_quantity(wrong_icon) is None
    task.open_cultivation.side_effect = lambda: show(guide)
    assert task.verify_material_claim(SKILL, 240, target) == 180
    assert task.goals == []
    task.info_set.assert_any_call(TARGET, '已达标')
    task.click.assert_not_called()
    assert task.confirms_hidden_material(SKILL, '其他角色') is None


def test_missing_row_is_not_completion_if_the_matching_reward_is_too_small():
    task = cultivation_task()
    task.goals = [MaterialGoal(TARGET, 3, 5, SKILL, 2)]
    task.read_remaining_stamina = Mock(return_value=180)
    task.read_goals = Mock(return_value=[])
    task.matching_claim_quantity = Mock(return_value=1)
    task.confirms_hidden_material = Mock(return_value=True)

    with pytest.raises(CultivationError, match='原培养目标'):
        task.verify_material_claim(SKILL, 240, ClaimTarget('千咲', None))

    task.confirms_hidden_material.assert_not_called()
    task.click.assert_not_called()
