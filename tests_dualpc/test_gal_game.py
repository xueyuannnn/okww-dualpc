import json
import os
from pathlib import Path
import subprocess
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
