import json
import os
from pathlib import Path
import subprocess
import sys
from types import SimpleNamespace
from unittest.mock import Mock

import cv2
import numpy as np
import pytest

from ok import Box
from src.task.GalGameTask import GalGameTask


@pytest.mark.parametrize(
    "brightness,skip,marker,central_text,expected",
    [
        (16, False, False, True, True),
        (37, True, True, True, True),
        (37, True, False, True, False),
        (37, False, True, True, False),
        (37, True, True, False, False),
        (85, True, True, True, False),
    ],
)
def test_narration_requires_both_icons_on_dim_scenery(brightness, skip, marker, central_text, expected):
    frame = np.full((1080, 1920, 3), brightness, np.uint8)
    if skip:
        frame[56:92, 1821:1835] = 240
    if marker:
        frame[1043:1057, 951:969] = 240
    task = SimpleNamespace(frame=frame, height=1080, width=1920)
    boxes = [Box(415, 498, 1080, 80, name="你和长离意识到")] if central_text else []
    assert bool(GalGameTask._narration(task, boxes)) is expected


def test_exam_continues_when_the_highlighted_number_is_missing_from_ocr():
    class ExamScreen(GalGameTask):
        width, height = 1920, 1080
        frame = np.zeros((height, width, 3), np.uint8)
        _active_date = None

    task = object.__new__(ExamScreen)
    answer = Box(1336, 770, 43, 35, name="28")
    boxes = [
        Box(844, 139, 895, 39, name="阿布校长从1楼走到4楼用了12分钟。若全程保持相同速度，它从1楼"),
        Box(848, 185, 305, 34, name="走到8楼需要多少分钟?"),
        answer,
        Box(1336, 909, 41, 37, name="21"),
    ]
    assert task._full_choice(boxes) is None
    assert task._full_choice([*boxes, Box(782, 633, 27, 31, name="F")]) is answer


def test_visited_festival_square_does_not_block_other_locations():
    task = SimpleNamespace(width=1920, height=1080, _skipped_outings={"中央广场"})
    square = Box(693, 499, 125, 36, name="中央广场")
    square_marker = Box(691, 445, 125, 39, name="成人礼庆典")
    other_marker = Box(362, 789, 130, 33, name="成人礼庆典")
    boxes = [square, square_marker, other_marker]
    assert GalGameTask._skipped_outing(task, boxes, square_marker)
    assert not GalGameTask._skipped_outing(task, boxes, other_marker)


def test_map_badge_over_fixed_stats_is_not_bound_to_hud_text():
    class MapScreen(GalGameTask):
        width, height = 1920, 1080
        frame = np.zeros((height, width, 3), np.uint8)
        _skipped_outings = set()

    task = object.__new__(MapScreen)
    for x, y in ((239, 648), (1419, 694)):
        cv2.circle(task.frame, (x, y), 23, (20, 20, 245), -1)
        cv2.rectangle(task.frame, (x - 4, y - 12), (x + 4, y + 12), (255, 255, 255), -1)

    popularity = Box(103, 670, 64, 24, name="人气")
    street = Box(1298, 704, 78, 28, name="街道")
    marker, _ = task._map_marker([popularity, street])
    assert marker is street


def test_reward_claim_waits_when_the_frame_has_a_different_reward_page():
    class Task(GalGameTask):
        width, height = 1920, 1080

    task = object.__new__(Task)
    launch = Box(78, 762, 150, 45, name="常驻奖励")
    claim = Box(1624, 232, 107, 35, name="领取奖励")
    correct_page = [Box(128, 53, 112, 32, name="常驻奖励"), claim]
    wrong_page = [Box(128, 53, 112, 32, name="限时奖励"), claim]
    task._read = Mock(side_effect=[correct_page] + [wrong_page] * 8)
    task.wait_until = lambda predicate, **_: predicate()
    task.click = Mock()
    task.sleep = Mock()

    with pytest.raises(RuntimeError, match="无法确认常驻奖励的领取状态"):
        task._claim_rewards("常驻奖励", launch)
    task.click.assert_called_once_with(launch, after_sleep=.55)


def _recorded_sola_frame(path, tmp_path):
    replay = os.getenv("OKWW_SOLA_REWARD_REPLAY")
    runtime = os.getenv("OKWW_NATIVE_REPLAY_ROOT")
    if not replay or not runtime:
        pytest.skip("Set OKWW_SOLA_REWARD_REPLAY and OKWW_NATIVE_REPLAY_ROOT to run the recorded frames")

    runtime = Path(runtime)
    picture = Path(replay) / path
    frame = cv2.imdecode(np.fromfile(picture, dtype=np.uint8), cv2.IMREAD_COLOR)
    assert frame is not None
    height, width = frame.shape[:2]

    def offline_ocr(region):
        x, y, right, bottom = (round(v * size) for v, size in zip(region, (width, height) * 2))
        crop = tmp_path / "crop.png"
        ok, png = cv2.imencode(".png", frame[y:bottom, x:right])
        assert ok
        crop.write_bytes(png.tobytes())
        reply = subprocess.run(
            [str(runtime / "native_runtime_check.exe"), "--root", str(runtime),
             "--models", str(runtime / "assets/ocr/ppocrv6-small"), "--image", str(crop)],
            cwd=runtime, capture_output=True, check=True, text=True, encoding="utf-8", timeout=30,
        )
        result = json.loads(reply.stdout)
        assert result["ok"] and not result["hardware_input_sent"]
        return [Box(x + left, y + top, w, h, name=line["text"], confidence=line["confidence"])
                for line in result["lines"] for left, top, w, h in [line["box"]]]

    class ScreenTask(GalGameTask):
        @property
        def frame(self):
            return frame

        @property
        def width(self):
            return width

        @property
        def height(self):
            return height

    task = object.__new__(ScreenTask)
    task.reset_to_start()
    task.ocr = Mock(side_effect=lambda *region: offline_ocr(region))
    task.click = Mock()
    return task, offline_ocr


def test_recorded_ending_save_prompt_can_resume_without_leaving_the_story(tmp_path):
    task, ocr = _recorded_sola_frame("dec02-beta121-sola-resume-post-narration/capture-frame.png", tmp_path)
    boxes = ocr((0, 0, 1, .987))
    button = task._label(boxes, "确认", (.43, .77, .57, .92))
    assert button and task._resume_state(boxes)
    assert not task._resume_state([button])
    assert not task._ending_save_prompt([button, Box(652, 465, 604, 34, name="是否保存当前游戏进度")])
    assert task._play_step(boxes, None)
    task.click.assert_called_once_with(button, after_sleep=.55)
    assert not task._black_shores_prompt_confirmed


@pytest.mark.parametrize("all_claimed", [False, True])
def test_recorded_black_shores_prompt_resumes_without_restarting_the_saved_journey(tmp_path, all_claimed):
    task, ocr = _recorded_sola_frame("dec02-beta119-uu-sola-dec03-confirm-before/capture-frame.png", tmp_path)
    prompt = ocr((0, 0, 1, 1))
    button = task._label(prompt, "确认", (.43, .77, .57, .92))
    assert button
    assert task._resume_state(prompt)
    assert not task._resume_state([button])
    lobby = [Box(1590, 795, 154, 43, name="开始新学期"), Box(1590, 900, 154, 43, name="继续旅程")]
    task._read = Mock(side_effect=[prompt, prompt, lobby])
    task.wait_until = lambda predicate, **_: predicate()
    task.screenshot = Mock()

    def collect_rewards(boxes, parent):
        assert boxes is lobby and parent(boxes)
        task._claim_log["常驻奖励"] = "15/15" if all_claimed else "12/15"
        task._astrite_remaining.update({"限时奖励": 0, "常驻奖励": 0 if all_claimed else 1})
        return boxes

    task._collect_rewards = Mock(side_effect=collect_rewards)
    if all_claimed:
        assert task.run() == {"常驻奖励": "15/15"}
    else:
        with pytest.raises(RuntimeError, match="已返回活动大厅，游戏提示前往黑海岸找守岸人"):
            task.run()
    task.click.assert_called_once_with(button, after_sleep=.55)
    task._collect_rewards.assert_called_once()
    assert task._read.call_count == 3


def test_recorded_black_shores_world_recovery_stops_at_the_confirmed_beacon(tmp_path):
    captures = (
        "dec02-qa-after-free-nest-interrupt",
        "dec02-beta124-sola-quest-journal-view",
        "dec02-beta124-sola-quest-map",
        "dec02-beta124-sola-event-map-go-after",
        "dec02-beta124-sola-beacon-distance",
    )
    pages = []
    for capture in captures:
        task, ocr = _recorded_sola_frame(f"{capture}/capture-frame.png", tmp_path)
        pages.append(ocr((0, 0, 1, .987)))
    world, journal, map_page, dialog, arrival = pages
    assert task._shores_world_distance(world) == 4489
    assert task._shores_world_distance(arrival) == 31
    assert task._shores_journal_go(journal).name == "前往"
    assert task._shores_map_go(map_page).name == "前往"
    assert task._shores_travel_confirm(dialog).name == "确认"
    assert task._shores_journal_go([b for b in journal if "第二索拉学院" not in b.name]) is None
    assert task._shores_map_go([b for b in map_page if "守岸人" not in b.name]) is None
    assert task._shores_travel_confirm([b for b in dialog if "追踪目标" not in b.name]) is None

    task._read = Mock(side_effect=pages)
    task.send_key = Mock()
    task.log_info = Mock()
    task.info_set = Mock()
    task.screenshot = Mock()
    task.wait_until = lambda predicate, **_: predicate()
    with pytest.raises(RuntimeError, match="31 米.*与守岸人交谈"):
        task.run()
    task.send_key.assert_called_once_with("j", down_time=.12, after_sleep=.6)
    assert [call.args[0].name for call in task.click.call_args_list] == ["前往", "前往", "确认"]
    assert all(call.kwargs == {"down_time": .12, "after_sleep": .65}
               for call in task.click.call_args_list)
    assert not task._story_ending
    assert not task._claim_log

    task._read = Mock(return_value=arrival)
    task.click.reset_mock()
    task.send_key.reset_mock()
    with pytest.raises(RuntimeError, match="31 米.*与守岸人交谈"):
        task.run()
    task.send_key.assert_not_called()
    task.click.assert_not_called()


def test_black_shores_does_not_act_on_unrelated_world_tasks():
    class ScreenTask(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(ScreenTask)
    boxes = [Box(44, 269, 280, 35, name="潮声、海岸与水蓝色的夜晚"),
             Box(53, 315, 350, 32, name="与守岸人交谈，前往「不同的地点」"),
             Box(55, 352, 70, 29, name="4489米")]
    assert task._shores_world_distance(boxes) is None
    task._read = Mock(return_value=boxes)
    task._resume_state = Mock(return_value=False)
    task.send_key = Mock()
    task.click = Mock()
    task.wait_until = lambda predicate, **_: predicate()
    with pytest.raises(RuntimeError, match="请先打开"):
        task.run()
    task.send_key.assert_not_called()
    task.click.assert_not_called()


@pytest.mark.parametrize("guard", ["options", "playtime"])
def test_black_shores_stops_when_journal_options_or_playtime_confirmation_are_missing(guard):
    class ScreenTask(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(ScreenTask)
    world = [Box(41, 266, 322, 34, name="潮声、海岸与水蓝色的夜晚"),
             Box(53, 314, 352, 33, name="与守岸人交谈，前往「漂泊的终点」"),
             Box(55, 353, 67, 24, name="4489米")]
    next_page = [Box(719, 476, 482, 34, name="您的游玩时长已经达到3小时"),
                 Box(1220, 650, 73, 44, name="确认")] if guard == "playtime" else []
    task.next_frame = Mock()
    task.ocr = Mock(side_effect=[world, next_page])
    task.screenshot = Mock()
    task.send_key = Mock()
    task.click = Mock()
    task.wait_until = lambda predicate, **_: predicate()
    with pytest.raises(RuntimeError, match="游戏时长" if guard == "playtime" else "任务日志"):
        task.run()
    task.send_key.assert_called_once_with("j", down_time=.12, after_sleep=.6)
    task.click.assert_not_called()


@pytest.mark.parametrize("next_state, expected_clicks", [
    ("same journal", 2), ("still stuck", 2), ("late map", 1), ("changed journal", 1), ("moved button", 1),
])
def test_recorded_uu_journal_retry_requires_two_fresh_matching_pages(tmp_path, next_state, expected_clicks):
    task, ocr = _recorded_sola_frame(
        "profile-dec02-beta125-uu-sola-from-xinzhi/screenshots/errors/20261202-195124-353.png",
        tmp_path,
    )
    journal = ocr((0, 0, 1, .987))
    button = task._shores_journal_go(journal)
    assert button is not None
    _, ocr_map = _recorded_sola_frame("dec02-beta124-sola-quest-map/capture-frame.png", tmp_path)
    map_page = ocr_map((0, 0, 1, .987))
    changed = [b for b in journal if "第二索拉学院" not in b.name]
    shifted = [b for b in journal if b is not button] + [Box(button.x + 75, button.y, 45, 30, name="前往")]
    last_frames = {
        "same journal": [journal, journal, map_page],
        "still stuck": [journal, journal, journal],
        "late map": [journal, map_page],
        "changed journal": [journal, changed],
        "moved button": [journal, shifted],
    }
    task._read = Mock(side_effect=[journal, *last_frames[next_state]])
    task.log_info = Mock()
    task.sleep = Mock()
    task.wait_until = lambda predicate, **_: predicate()

    result = task._open_shores_map_from_journal(button)

    if next_state in {"same journal", "late map"}:
        assert result is task._shores_map_go(map_page)
    else:
        assert result is None
    assert task.click.call_count == expected_clicks
    assert all(call.args[0] is button and call.kwargs == {"down_time": .12, "after_sleep": .65}
               for call in task.click.call_args_list)


def test_right_dialogue_choice_survives_missing_key_ocr(tmp_path):
    task, offline_ocr = _recorded_sola_frame(
        "profile-dec02-beta118-card-sola-resume/screenshots/errors/20261202-014919-941.png",
        tmp_path,
    )
    page = [box for box in offline_ocr((0, 0, 1, .987)) if box.name.strip() != "F"]
    option = next(box for box in page if "骑士与冒险者" in box.name)
    assert task._resume_state(page)
    assert task._play_step(page, None)
    task.click.assert_called_once_with(option, after_sleep=.65)
    task.click.reset_mock()
    for left, right in ((.66, .685), (.688, .705)):
        altered = task.frame.copy()
        altered[option.y:option.y + 70, round(left * task.width):round(right * task.width)] = 0
        task_type = type("ChoiceWithoutMarker", (type(task),), {"frame": property(lambda _: altered)})
        variant = object.__new__(task_type)
        variant.reset_to_start()
        variant.click = Mock()
        variant.ocr = Mock(return_value=[])
        assert not variant._right_dialogue_choice(page)
        assert not variant._dialogue(page)
        variant.click.assert_not_called()


@pytest.mark.parametrize("capture", [
    "dec01-beta91-sola-rewards-page",
    "dec01-beta98-card-sola-reward-proof",
])
def test_recorded_reward_page_with_performance_overlay(capture, tmp_path):
    task, offline_ocr = _recorded_sola_frame(f"{capture}/capture-frame.png", tmp_path)

    page = offline_ocr((0, 0, 1, .987))
    header = offline_ocr((.035, .035, .18, .09))
    assert not any(box.name == "常驻奖励" for box in page)
    assert any("常驻奖励" in box.name for box in header)
    claims = [box for box in page if box.name == "领取奖励"]
    assert len(claims) == 2

    task.sleep = Mock()
    task.wait_until = lambda predicate, **_: predicate()
    first = claims[0]
    completed = Box(first.x, first.y, first.width, first.height, name="已领取")
    settled = [box for box in page if box not in claims] + [completed]
    task.ocr = Mock(side_effect=lambda *region: header if region[0] < .1 else [completed])
    task._read = Mock(return_value=page)
    assert task._reward_page("常驻奖励")
    assert not task._reward_page("限时奖励")

    menu_button = Box(78, 762, 150, 45, name="常驻奖励")
    menu = [menu_button, Box(1600, 800, 133, 35, name="开始新学期")]
    after_first = [box for box in page if box is not first]
    task._read.side_effect = [page, page, after_first, settled, settled, menu]
    task.wait_until = lambda predicate, **_: predicate() or predicate()
    task.click = Mock()
    assert task._collect_rewards(menu, task._lobby) is menu
    assert [call.args[0] for call in task.click.call_args_list[:3]] == [menu_button, *claims]
    assert task.click.call_args_list[-1].args == (.954, .067)
    assert "常驻奖励" in task._astrite_remaining


@pytest.mark.parametrize("capture,requires_button_ocr", [
    ("dec01-beta105-sola-march26/capture-frame.png", False),
    ("profile-dec01-beta105-dxgi-sola-second-year/logs/diagnostics/"
     "20261201-150815-095-abccbf3d/screenshot.png", True),
])
def test_recorded_course_unlock_can_resume_and_confirm(capture, requires_button_ocr, tmp_path):
    task, offline_ocr = _recorded_sola_frame(capture, tmp_path)
    page = offline_ocr((0, 0, 1, .987))
    assert task._unlock_notice(page) == "可以进行「货品整理」了！"
    assert (not any(box.name == "确认" for box in page)) == requires_button_ocr
    assert task._resume_state(page)
    assert task._play_step(page, None)
    assert task.ocr.call_count == (2 if requires_button_ocr else 0)
    task.click.assert_called_once()
    button = task.click.call_args.args[0]
    assert button.name.strip() in ("确认", "确人")
    x, y = button.center()
    assert 925 <= x <= 1005 and 878 <= y <= 922


def test_recorded_unrelated_tower_confirm_does_not_resume_or_click(tmp_path):
    task, offline_ocr = _recorded_sola_frame(
        "dec01-beta104-world-before-forgery/capture-frame.png", tmp_path,
    )
    page = offline_ocr((0, 0, 1, .987))
    assert any(box.name == "确认" for box in page)
    assert task._unlock_notice(page) is None
    assert not task._resume_state(page)
    assert not task._play_step(page, None)
    task.click.assert_not_called()


@pytest.mark.parametrize("capture", [
    "dec01-beta107-sola-may25-followup/capture-frame.png",
    "profile-dec01-beta107-dxgi-sola-hall-direction/logs/diagnostics/"
    "20261201-155644-895-002f605c/screenshot.png",
])
def test_recorded_milestone_unlock_can_resume_and_confirm(capture, tmp_path):
    task, offline_ocr = _recorded_sola_frame(capture, tmp_path)
    page = offline_ocr((0, 0, 1, .987))
    notice = task._unlock_notice(page)
    assert "历程节点" in notice and "现已开放" in notice
    assert task._date(page) is None
    task._read = Mock(return_value=page)
    task.wait_until = lambda predicate, **_: predicate()
    assert task.verify_start_state()
    assert task._play_step(page, None)
    task.click.assert_called_once()
    button = task.click.call_args.args[0]
    assert button.name.strip() in ("确认", "确人")
    x, y = button.center()
    assert 925 <= x <= 1005 and 878 <= y <= 922


@pytest.mark.parametrize("obstruction", ["取消", "购买", "消耗100学院徽记", "花费50学院徽记", "扣除50学院徽记"])
def test_milestone_notice_never_confirms_a_choice_or_cost(obstruction):
    class Task(GalGameTask):
        width, height = 1920, 1080

    task = object.__new__(Task)
    task.click = Mock()
    task.ocr = Mock()
    title = Box(654, 465, 605, 34, name="「历程节点」：现在是...备战时刻。现已开放！")
    confirm = Box(904, 878, 131, 42, name="确认")
    extra = Box(540, 876, 146, 35, name=obstruction)
    assert not task._resume_state([title, confirm, extra])
    assert not task._play_step([title, confirm, extra], None)
    task.ocr.assert_not_called()
    task.click.assert_not_called()


def test_milestone_fallback_does_not_reinterpret_an_unrelated_prompt():
    class Task(GalGameTask):
        width, height = 1920, 1080
        frame = np.full((height, width, 3), 180, np.uint8)

    task = object.__new__(Task)
    task.reset_to_start()
    task.click = Mock()
    task.ocr = Mock(return_value=[Box(904, 878, 131, 42, name="确人", confidence=.99)])
    unrelated = Box(654, 465, 605, 34, name="商店：备战礼包。现已开放！")
    assert task._unlock_notice([unrelated]) is None
    assert not task._play_step([unrelated], None)
    task.ocr.assert_not_called()
    task.click.assert_not_called()


@pytest.mark.parametrize("capture", [
    "profile-dec01-beta107-dxgi-sola-milestone-confirm/logs/diagnostics/"
    "20261201-160740-230-b2e4e4e8/screenshot.png",
    "dec01-beta105-sola-unlock-advanced/capture-frame.png",
])
def test_recorded_course_transition_recovers_with_the_visible_speed_hint(tmp_path, monkeypatch, capture):
    task, offline_ocr = _recorded_sola_frame(capture, tmp_path)
    page = offline_ocr((0, 0, 1, .987))
    status = task._course_transition(page)
    assert status
    if "diagnostics" in capture:
        assert not any(box.name in ("Ctrl", "倍速播放") for box in page)
    task._read = Mock(side_effect=[page, []])
    task.verify_start_state = Mock(return_value=True)
    task.log_info = Mock()
    task.sleep = Mock()
    task.send_key = Mock()
    task._play_step = Mock(return_value=True)
    task._all_rewards_earned = Mock(return_value=True)
    monkeypatch.setattr(sys.modules[GalGameTask.__module__], "monotonic", lambda: 0)
    assert task.run() == {}
    task.send_key.assert_called_once_with("ctrl", down_time=1.4, after_sleep=.25)
    task._play_step.assert_called_once_with([], None)
    task.click.assert_not_called()
    assert [log.args[0] for log in task.log_info.call_args_list[-3:]] == [
        f"等待课程过场：{status.name}", "课程过场已发送 Ctrl 加速", "课程过场已结束，用时 0.0 秒",
    ]


@pytest.mark.parametrize("hint,delivered", [(False, False), (True, False), (True, True)])
def test_course_transition_has_one_deadline_even_with_speed_retries(monkeypatch, hint, delivered):
    class Task(GalGameTask):
        width, height = 1920, 1080

    task = object.__new__(Task)
    date = Box(78, 56, 117, 60, name="07/03")
    status = Box(786, 962, 285, 40, name="正在学习通识课程.")
    ctrl = Box(1756, 959, 36, 24, name="Ctrl")
    speed = Box(1723, 986, 95, 35, name="倍速播放")
    task._read = Mock(return_value=[date, status])
    task.verify_start_state = Mock(return_value=True)
    task.log_info = Mock()
    task.click = Mock()
    task.screenshot = Mock()
    task.send_key = Mock(return_value=delivered)
    task.ocr = Mock(return_value=[ctrl, speed] if hint else [ctrl])
    task._play_step = Mock(return_value=False)
    elapsed = 0

    def sleep(_):
        nonlocal elapsed
        elapsed += 10

    task.sleep = sleep
    monkeypatch.setattr(sys.modules[GalGameTask.__module__], "monotonic", lambda: elapsed)
    with pytest.raises(RuntimeError, match="课程过场长时间未结束"):
        task.run()
    assert 125 <= elapsed < 135
    assert (task.send_key.call_count > 1) is hint
    course_events = [log.args[0] for log in task.log_info.call_args_list if "课程过场" in log.args[0]]
    expected = ["等待课程过场：正在学习通识课程."]
    if delivered:
        expected.append("课程过场已发送 Ctrl 加速")
    assert course_events == expected
    task._play_step.assert_not_called()
    task.click.assert_not_called()
    task.screenshot.assert_called_once_with("galgame_stopped")


@pytest.mark.parametrize("text,top", [
    ("正在学习通识课程...", 510),
    ("是否学习通识课程？", 962),
    ("正在学习通识课程设置", 962),
])
def test_course_transition_requires_status_in_the_expected_region(text, top):
    task = SimpleNamespace(width=1920, height=1080)
    assert GalGameTask._course_transition(task, [Box(786, top, 285, 40, name=text)]) is None


def test_recorded_lottery_only_uses_the_exit_control(tmp_path):
    task, offline_ocr = _recorded_sola_frame(
        "dec01-beta106-sola-may-track/capture-frame.png", tmp_path,
    )
    page = offline_ocr((0, 0, 1, .987))
    assert task._resume_state(page)
    assert task._play_step(page, None)
    task.click.assert_called_once_with(.942, .067, after_sleep=.75)
    assert task._skipped_outings == {"中央广场"}


@pytest.mark.parametrize("entry", ["幸运抽赏", "吱吱！？~特别刮奖"])
def test_central_square_skips_the_optional_lottery_entry(entry):
    class Task(GalGameTask):
        width, height = 1920, 1080

    task = object.__new__(Task)
    task.reset_to_start()
    task.click = Mock()
    room = Box(102, 169, 95, 36, name="中央广场")
    activity = Box(1376, 534, 365, 37, name=entry)
    assert not task._lottery_screen([room, activity])
    assert task._visit_location([room, activity])
    assert task._skipped_outings == {"中央广场"}
    task.click.assert_called_once_with(.954, .068, after_sleep=.7)


def test_lottery_title_alone_cannot_trigger_the_exit_click():
    class Task(GalGameTask):
        width, height = 1920, 1080
        frame = np.empty((height, width, 3), np.uint8)

    task = object.__new__(Task)
    task.reset_to_start()
    task.click = Mock()
    page = [Box(1490, 137, 363, 53, name="吱吱！？~特别刮奖")]
    assert not task._lottery_screen(page)
    assert not task._play_step(page, None)
    task.click.assert_not_called()


def test_recorded_anniversary_searches_for_hall_instead_of_entering_plaza(tmp_path):
    task, offline_ocr = _recorded_sola_frame(
        "dec01-beta107-sola-festival-before-pan/capture-frame.png", tmp_path,
    )
    page = offline_ocr((0, 0, 1, .987))
    task._skipped_outings.add("中央广场")
    task.send_key = Mock()
    assert task._anniversary_map(page)
    assert task._anniversary_hall(page) is None
    assert task._date(page) == (5, 23)
    for _ in range(4):
        assert task._play_step(page, (5, 23))
        assert task.send_key.call_args.args == ("d",)
    assert not task._play_step(page, (5, 23))
    task.click.assert_not_called()
    assert task._skipped_outings == {"中央广场"}
    for text in ("就是今天啦", "参加学院百年校庆", "阶段目标", "角色档案"):
        required = task._label(page, text, contains=True)
        assert required is not None
        assert not task._anniversary_map([box for box in page if box is not required])


@pytest.mark.parametrize("clipped_text", [None, "个入背"])
def test_recorded_anniversary_map_pans_up_when_the_backpack_title_is_clipped(tmp_path, clipped_text):
    task, offline_ocr = _recorded_sola_frame(
        "dec01-beta107-sola-hall-real-landing/capture-frame.png", tmp_path,
    )
    page = offline_ocr((0, 0, 1, .987))
    assert not task._label(page, "个人背", (.48, .02, .66, .13), contains=True)
    if clipped_text:
        page.append(Box(994, 52, 143, 40, name=clipped_text))
    task.send_key = Mock()
    task._anniversary_pans = 1
    assert task._play_step(page, (5, 23))
    task.send_key.assert_called_once_with("w", down_time=.85, after_sleep=.5)
    task.click.assert_not_called()
    assert task.ocr.call_count == int(clipped_text is None)


@pytest.mark.parametrize("capture,partial", [
    ("dec01-beta107-sola-festival-map-before/capture-frame.png", False),
    ("profile-dec01-beta107-dxgi-sola-festival/logs/diagnostics/"
     "20261201-153955-039-2392d608/screenshot.png", True),
])
def test_recorded_anniversary_leaves_plaza_for_hall_and_dialogue(capture, partial, tmp_path):
    task, map_ocr = _recorded_sola_frame(
        "profile-dec01-beta106-dxgi-sola-lottery-exit/logs/diagnostics/"
        "20261201-153453-261-dcbcc4cb/screenshot.png", tmp_path,
    )
    venue, venue_ocr = _recorded_sola_frame(capture, tmp_path)
    frame_region = (0, 0, 1, .987)
    map_page, square = map_ocr(frame_region), venue_ocr(frame_region)
    crop = (.119, .217, .218, .279)
    title = venue._label(square, "学院百年", crop, contains=True)
    assert title is not None
    if partial:
        clipped = Box(title.x, title.y, title.width, title.height, name="学院百年")
        square = [clipped if box is title else box for box in square]

    # The hall and confirmation positions are recorded in the successful DXGI run log.
    hall = Box(1022, 662, 80, 44, name="礼堂")
    confirm = Box(1315, 878, 90, 44, name="确认")
    confirm_page = [Box(864, 462, 180, 44, name="是否外出"), confirm]
    task._read = Mock(return_value=confirm_page)
    assert task._play_step(square, (5, 23))
    assert task._skipped_outings == {"中央广场"}
    assert task._play_step([*map_page, hall], (5, 23))
    assert task._play_step(confirm_page, None)
    assert [click.args for click in task.click.call_args_list] == [
        (.954, .068), (hall,), (confirm,),
    ]
    story, story_ocr = _recorded_sola_frame("dec01-beta107-sola-hall-dialog/capture-frame.png", tmp_path)
    dialogue = story_ocr(frame_region)
    response = story._label(dialogue, "阿布吃晕碳了", (.70, .39, .97, .56), contains=True)
    assert response is not None
    assert story._play_step(dialogue, (5, 23))
    story.click.assert_called_once_with(response, after_sleep=.65)
    hidden = Box(1480, 214, 72, 38, name="礼堂")
    assert task._anniversary_hall([hidden]) is None
    assert task._anniversary_hall([hall, Box(1034, 480, 80, 44, name="礼堂")]) is None


@pytest.mark.parametrize("rejection", ["unknown", "purchase", "cancel", "missing_button"])
def test_course_unlock_will_not_confirm_an_unverified_dialog(rejection):
    class Task(GalGameTask):
        width, height = 1920, 1080

    task = object.__new__(Task)
    task.click = Mock()
    task.ocr = Mock(return_value=[])
    course = "未知活动" if rejection == "unknown" else "货品整理"
    boxes = [Box(782, 465, 339, 34, name=f"可以进行「{course}」了！")]
    if rejection != "missing_button":
        boxes.append(Box(904, 878, 131, 42, name="确认"))
    if rejection == "purchase":
        boxes.append(Box(843, 537, 235, 28, name="消耗100学院徽章"))
    if rejection == "cancel":
        boxes.append(Box(568, 878, 115, 42, name="取消"))
    assert not task._play_step(boxes, None)
    task.click.assert_not_called()


def test_one_unlock_can_be_followed_by_another_known_course():
    class Task(GalGameTask):
        width, height = 1920, 1080

    task = object.__new__(Task)
    task.click = Mock()
    first = Box(904, 878, 131, 42, name="确认")
    second = Box(910, 878, 130, 41, name="确认")
    assert task._play_step([Box(782, 465, 339, 34, name="可以进行「货品整理」了！"), first], None)
    assert task._play_step([Box(786, 468, 337, 31, name="可以进行『协助训练』了!"), second], None)
    assert [click.args[0] for click in task.click.call_args_list] == [first, second]


def test_real_permanent_reward_track_has_hidden_rows(tmp_path):
    task, ocr = _recorded_sola_frame("dec01-beta104-sola-fixed-claims-after/capture-frame.png", tmp_path)
    page = ocr((0, 0, 1, .987))
    top, bottom, start, end = task._reward_scrollbar()
    assert abs(top - 168) <= 4 and abs(start - top) <= 3
    assert abs(end - 461) <= 4 and abs(bottom - 1013) <= 4
    task._claim_log["常驻奖励"] = "9/15"
    task.scroll_relative = Mock()
    assert task._scan_reward_list("常驻奖励", page) == 1
    task.click.assert_not_called()
    task.scroll_relative.assert_not_called()


def _reward_scan_fixture(pages, count, *, wrong_title_at=None, title="常驻奖励"):
    # Each entry contains the thumb position and (objective id, state) rows.
    class Task(GalGameTask):
        width, height = 1280, 720

    task = object.__new__(Task)
    task.reset_to_start()
    task._claim_log[title] = count
    task.sleep = Mock()
    task.click = Mock()
    frames, screens = [], []
    for index, (thumb, states) in enumerate(pages):
        frame = np.full((720, 1280, 3), (190, 185, 152), np.uint8)
        if thumb:
            x = round(task.width * .957)
            frame[112:676, x-2:x+3] = (170, 152, 105)
            frame[thumb[0]:thumb[1], x-2:x+3] = (224, 230, 206)
        screen_title = "其他菜单" if index == wrong_title_at else title
        boxes = [Box(50, 40, 100, 28, name=screen_title)]
        for row, (number, state) in enumerate(states):
            y = 162 + row * 99
            frame[y-35:y+35, 500:1203] = (202, 223, 235)
            boxes.append(Box(505, y - 17, 115, 24, name=f"任务目标{number}"))
            boxes.append(Box(1085, y - 11, 65, 22, name="进行中" if state == "星声" else state))
            if state == "星声":
                frame[y-18:y+18, 856:902] = (230, 158, 65)
        frames.append(frame)
        screens.append(boxes)
    task._page_index = 0
    Task.frame = property(lambda self: frames[self._page_index])
    task._read = lambda: screens[task._page_index]
    task.ocr = Mock(return_value=[])
    def scroll(x, y, count):
        assert (x, y) == (.55, .51) and count in (-2, 6)
        task._page_index = min(task._page_index + 1, len(pages) - 1)
    task.scroll_relative = Mock(side_effect=scroll)
    return task


@pytest.mark.parametrize("last,expected", [("星声", 1), ("进行中", 0), ("领取奖励", None)])
def test_reward_scan_uses_overlapping_pages(last, expected):
    progress = lambda *numbers: [(n, "进行中") for n in numbers]
    task = _reward_scan_fixture([
        ((112, 332), progress(1, 2, 3)),
        ((244, 464), progress(2, 3, 4)),
        ((370, 590), progress(3, 4, 5)),
        ((456, 676), progress(4, 5) + [(6, last)]),
    ], "9/15")
    assert task._scan_reward_list("常驻奖励", task._read()) == expected
    assert task.scroll_relative.call_count == 3
    task.click.assert_not_called()


@pytest.mark.parametrize("pages,count,expected", [
    ([((112, 676), [(1, "进行中"), (2, "进行中")])], "13/15", 0),
    ([((112, 676), [(1, "进行中")])], "13/15", None),
    ([(None, [(1, "进行中")])], "14/15", None),
    ([((112, 332), [(1, "进行中")])], "14/15", None),
    ([((456, 676), [(1, "进行中")])], "14/15", None),
    ([((112, 332), [(1, "进行中")]), ((456, 676), [(2, "进行中")])], "13/15", None),
    ([((112, 332), [(1, "进行中")]), ((244, 464), [(1, "进行中")])], "14/15", None),
    ([((112, 676), [(1, "进行中")])], None, None),
])
def test_reward_scan_needs_confirmed_extent_and_all_rows(pages, count, expected):
    task = _reward_scan_fixture(pages, count)
    assert task._scan_reward_list("常驻奖励", task._read()) == expected
    assert task.scroll_relative.call_count <= 1
    task.click.assert_not_called()


def test_reward_scan_stops_at_page_change_and_bounds_wheel_attempts():
    pages = [((112 + i * 12, 332 + i * 12), [(i + 1, "已领取")]) for i in range(20)]
    task = _reward_scan_fixture(pages, "15/15", wrong_title_at=1)
    assert task._scan_reward_list("常驻奖励", task._read()) is None
    assert task.scroll_relative.call_count == 1
    task = _reward_scan_fixture(pages, "15/15")
    assert task._scan_reward_list("常驻奖励", task._read()) is None
    assert task.scroll_relative.call_count == 15


def test_reward_scan_reopens_at_bottom_and_returns_to_the_start_before_certifying():
    pages = [
        ((456, 676), [(4, "进行中"), (5, "进行中")]),
        ((112, 332), [(1, "进行中"), (2, "进行中")]),
        ((252, 472), [(2, "进行中"), (3, "进行中")]),
        ((386, 606), [(3, "进行中"), (4, "进行中")]),
        ((456, 676), [(4, "进行中"), (5, "进行中")]),
    ]
    task = _reward_scan_fixture(pages, "10/15")
    assert task._scan_reward_list("常驻奖励", task._read()) == 0
    assert [call.args[-1] for call in task.scroll_relative.call_args_list] == [6, -2, -2, -2]
    task.click.assert_not_called()


def test_reward_collection_drops_previous_certainty_when_a_tab_is_missing():
    task = _reward_scan_fixture([((112, 676), [(1, "已领取")])], "15/15")
    task._astrite_remaining.update({"限时奖励": 0, "常驻奖励": 0})
    assert task._all_rewards_earned()
    with pytest.raises(RuntimeError, match="尚未核对完整奖励列表"):
        task._collect_rewards([], task._lobby)
    assert not task._all_rewards_earned()
    task.click.assert_not_called()
