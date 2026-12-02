"""Offline adapters: activity workflows must never create a local input backend."""
import json
import re
from types import SimpleNamespace
from unittest.mock import Mock

import pytest
import numpy as np

from dualpc.settings import Settings
from src.task.native_activity import NativeActivity
from src.task.CultivationTask import CultivationError, CultivationTask, EchoRow, MaterialGoal
from src.task.GalGameTask import GalGameTask
from src.task.RahaiBlocksTask import RahaiBlocksTask
from src.task import rahai_blocks
from src.task.rahai_blocks import Board, Piece, choose_move


@pytest.mark.parametrize(('source', 'protocol'), [
    ('card', 'kmbox_net'), ('desktop', 'sendinput'), ('browser', 'sendinput'),
])
def test_native_workers_accept_host_device_configuration(tmp_path, source, protocol):
    path = tmp_path / 'dualpc.json'
    path.write_text(json.dumps({
        'capture': {'source': source, 'recognition_mode': 'remote', 'cloud_browser': 'chrome',
                    'output_width': 2560, 'output_height': 1440},
        'kmbox': {'protocol': 'browser' if source == 'browser' else protocol,
                  'native_input_option': True},
        'game_language': 'zh_CN',
        'native_setting': True,
    }), encoding='utf-8')
    settings = Settings.load(path, native_host=True)
    assert settings.capture.source == ('desktop' if source == 'browser' else source)
    assert settings.capture.output_width == 2560
    assert settings.capture.output_height == 1440
    assert settings.capture.recognition_mode == 'remote'
    assert settings.kmbox.protocol == protocol
    if source == 'browser':
        assert not settings.kmbox.target_enabled
    with pytest.raises(ValueError, match='Unknown configuration fields'):
        Settings.load(path)


def test_activity_ocr_preserves_host_coordinates_and_matches_text():
    channel = SimpleNamespace(request=Mock(return_value={
        'sequence': 42,
        'lines': [dict(text='开始挑战', box=[100, 200, 80, 30], confidence=.99),
                  dict(text='进行中 1/2', box=[200, 400, 90, 20], confidence=.95)]}))
    task = NativeActivity()
    task.executor = SimpleNamespace(interaction=SimpleNamespace(native_channel=channel))
    boxes = task.ocr(.1, .2, .3, .4, match=re.compile('进行中'))
    assert len(boxes) == 1
    assert (boxes[0].x, boxes[0].y, boxes[0].name) == (200, 400, '进行中 1/2')
    channel.request.assert_called_once_with('activity_ocr', x=.1, y=.2, to_x=.3, to_y=.4, threshold=.2)


@pytest.mark.parametrize('focused', [True, False])
def test_rahai_cancel_releases_through_the_selected_native_backend(focused):
    class Task(RahaiBlocksTask):
        width = 1920
        height = 1080

        def __init__(self):
            self.waits = 0
            self._executor = SimpleNamespace(frame=np.zeros((1080,1920,3),np.uint8))

        def sleep(self, _):
            self.waits += 1
            if self.waits >= 2:
                raise RuntimeError('cancelled')

    task = Task()
    board = Board(0, (Piece(0, ((0, 0),), (1500, 700)),))
    move = choose_move(board)
    interaction = SimpleNamespace(move=Mock(), mouse_down=Mock(),
        clickable=Mock(return_value=focused), client=SimpleNamespace(release_all=Mock()))
    # The initial focus guard must pass; focus can be lost after pressing.
    interaction.clickable.side_effect = [True, True, focused]
    with pytest.raises(RuntimeError, match='cancelled'):
        task._place(interaction, board, move)
    interaction.mouse_down.assert_called_once()
    interaction.client.release_all.assert_called_once()


def test_activity_import_has_no_pynput_or_direct_input_escape_hatch():
    import inspect
    source = inspect.getsource(RahaiBlocksTask)
    assert 'PynputInteraction' not in source
    assert 'pynput' not in source
    assert 'self.executor.interaction' in source


def test_rahai_locked_rows_remain_visible_during_list_scrolling():
    from ok import Box

    class Task(RahaiBlocksTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    task._event_title = Mock(return_value=True)
    task.ocr = Mock(return_value=[
        Box(700, 211, 180, 26, name='赫利俄斯之炽'),
        Box(730, 435, 265, 25, name='完成前置关卡后解锁'),
    ])
    rows = task._stage_list()
    assert len(rows) == 1 and rows[0][0].name == '赫利俄斯之炽'


def test_rahai_moves_clipped_card_into_view_and_rechecks_the_target():
    from ok import Box
    from src.task.RahaiBlocksTask import ChallengeFailed

    class Task(RahaiBlocksTask):
        width = 1280
        height = 720

    # OCR boxes from the Moonlight failure, with the fourth card cut off on the right.
    def card(offset, name='虚诞之地'):
        return Box(1080 + offset, 385, 86, 29, name=name), Box(1097 + offset, 532, 124, 30, name='进行中...(1/2)')

    task = object.__new__(Task)
    task.wait_until = lambda condition, **_: condition()
    task._stage_list = Mock(side_effect=[[card(0)], [card(-250)], [card(-250)]])
    task._stage_details = Mock(side_effect=[False, False, False, False, True])
    task._detail_heading = Mock(return_value='虚诞之地')
    task._swipe_stage_list = Mock()
    task.log_info = Mock()
    task.click = Mock()
    interaction = Mock()
    task._open_stage(interaction, '虚诞之地', 1, 2)
    task._swipe_stage_list.assert_called_once_with(interaction, 1, .17)
    first, second = task.click.call_args_list
    assert .7 < first.args[0] < .83
    assert .6 < first.args[1] < .7
    assert second.args[0].x == 847

    task._stage_details = Mock(return_value=False)
    task._stage_list = Mock(side_effect=[[card(0)], [card(-250, '与你的黄昏')]])
    task.click.reset_mock()
    with pytest.raises(ChallengeFailed, match='虚诞之地'):
        task._open_stage(interaction, '虚诞之地', 1, 2)
    task.click.assert_not_called()

    task._stage_list = Mock(return_value=[card(-1020)])
    task._stage_details = Mock(side_effect=[False, True])
    task._swipe_stage_list.reset_mock()
    task._open_stage(interaction, '虚诞之地', 1, 2)
    task._swipe_stage_list.assert_not_called()
    assert .15 < task.click.call_args.args[0] < .17


def test_rahai_starts_the_confirmed_difficulty_at_the_recognized_button():
    from ok import Box

    task = object.__new__(RahaiBlocksTask)
    interaction = Mock()
    title = Box(0, 0, 0, 0, name='虚诞之地')
    button = Box(1470, 975, 180, 42, name='开始挑战')
    task._open_stage = Mock()
    task._detail_heading = Mock(return_value=title.name)
    task.ocr = Mock(side_effect=[[], [title], [title], [title]])
    task.wait_until = lambda condition, **_: condition()
    task._challenge_button = Mock(return_value=button)
    task._stage_details = Mock(return_value=False)
    task._ready_board = Mock(return_value=True)
    task._play_and_claim = Mock()
    task.next_frame = Mock()
    task.log_info = Mock()
    task.click = Mock()
    task._challenge(interaction, title, 1, 2)
    task._open_stage.assert_called_once_with(interaction, '虚诞之地', 1, 2)
    assert task.click.call_args_list[0].args == (.085, .276)
    assert task.click.call_args_list[1].args == (button,)
    task._play_and_claim.assert_called_once_with(interaction, score_mode=False, stage_name='虚诞之地')


def test_rahai_streamed_board_distinguishes_blue_background_from_tiles():
    frame = np.full((rahai_blocks.HEIGHT, rahai_blocks.WIDTH, 3), 221, np.uint8)
    frame[90:1064, 520:1520] = (168, 51, 32)
    frame[90:211, 539:659] = (40, 137, 249)
    frame[211:333, 659:782] = (251, 138, 101)
    frame[333:454, 782:903] = (115, 112, 111)
    for cy in rahai_blocks.TRAY_LAYOUTS[0]:
        frame[cy-95:cy+95, 1692:1880] = (88, 33, 27)
        frame[cy-19:cy+19, 1766:1805] = (40, 137, 249)
    # A small status glyph in a tray must not expand the piece bounds.
    frame[421:428, 1741:1750] = (40, 222, 110)

    board = rahai_blocks.read_board(frame)
    assert board is not None
    assert board.mask == (1 << 0) | (1 << 9) | (1 << 18)
    assert board.fixed == 1 << 18
    assert [piece.cells for piece in board.pieces] == [((0, 0),), ((0, 0),)]


def test_rahai_bright_tray_background_preserves_holes_in_l_piece():
    from src.task.rahai_blocks import BOARD_X, BOARD_Y, CELL, HEIGHT, TRAY_X, WIDTH, Move

    frame = np.full((HEIGHT, WIDTH, 3), 221, dtype=np.uint8)
    frame[90:1064, 520:1520] = (168, 51, 32)
    for center_y in rahai_blocks.TRAY_LAYOUTS[1]:
        frame[center_y - 95:center_y + 95, 1692:1880] = (88, 33, 27)

    yellow = (35, 247, 246)
    tray_y = rahai_blocks.TRAY_LAYOUTS[1][0]
    cells = ((0, 1), (1, 1), (2, 0), (2, 1))
    for col, row in cells:
        x = round(TRAY_X + (col - 1) * rahai_blocks.TILE)
        y = round(tray_y + (row - .5) * rahai_blocks.TILE)
        frame[y - 18:y + 19, x - 18:x + 19] = yellow

    board = rahai_blocks.read_board(frame)
    assert board is not None
    assert board.mask == 0
    assert [(piece.slot, piece.cells) for piece in board.pieces] == [(0, cells)]
    drop_row, drop_col = 0, 3
    mask = sum(1 << ((drop_row + row) * 8 + drop_col + col) for col, row in cells)
    move = Move(0, 0, drop_row, drop_col, cells, mask)
    for col, row in cells:
        x = round(BOARD_X + (drop_col + col + .5) * CELL)
        y = round(BOARD_Y + (drop_row + row + .5) * CELL)
        frame[y - 48:y + 49, x - 48:x + 49] = yellow
    assert rahai_blocks.preview_matches(frame, board, move)


def test_four_tray_search_keeps_a_valid_move_when_the_budget_expires(monkeypatch):
    shapes = (
        ((0, 0), (0, 1), (0, 2), (0, 3)),
        ((0, 0), (1, 0), (2, 0), (2, 1)),
        ((0, 0), (0, 1), (1, 0), (1, 1)),
        ((0, 0), (0, 1), (0, 2)),
    )
    board = Board(1, tuple(Piece(slot, cells, (0, 0)) for slot, cells in enumerate(shapes)))
    first = choose_move(board)
    assert first is not None
    # Expire during the second ply after the planner has evaluated one state.
    clock = Mock(side_effect=(0.0, 1.0, 4.0))
    monkeypatch.setattr(rahai_blocks, 'time', SimpleNamespace(monotonic=clock))
    excluded = {(first.slot, first.mask)}
    fallback = choose_move(board, excluded)
    assert fallback is not None
    assert not fallback.mask & board.mask
    assert (fallback.slot, fallback.mask) not in excluded
    assert clock.call_count == 3


def test_rahai_recovers_cursor_offset_only_for_the_expected_shape():
    from src.task.rahai_blocks import BOARD_X, BOARD_Y, CELL, HEIGHT, WIDTH, Move, drag_correction, preview_matches

    reference = np.full((HEIGHT, WIDTH, 3), (128, 55, 40), np.uint8)
    reference[92:208, 541:657] = (76, 44, 230)
    cells = ((0, 0), (0, 1), (1, 1))
    move = Move(0, 0, 2, 3, cells, (1 << 19) | (1 << 27) | (1 << 28))

    def draw_piece(shape, offset):
        frame = reference.copy()
        for x, y in shape:
            cx = round(BOARD_X + (move.col + x + .5) * CELL + offset[0])
            cy = round(BOARD_Y + (move.row + y + .5) * CELL + offset[1])
            frame[cy-58:cy+59, cx-58:cx+59] = (220, 196, 44)
        return frame

    displaced = draw_piece(cells, (76, -23))
    assert drag_correction(displaced, reference, move) == pytest.approx((-76, 23), abs=1)
    assert not preview_matches(displaced, Board(1, ()), move)
    assert preview_matches(draw_piece(cells, (0, 0)), Board(1, ()), move)
    assert drag_correction(draw_piece(((0, 0), (1, 0), (1, 1)), (76, -23)), reference, move) is None


@pytest.mark.parametrize(('pieces', 'badges', 'expected'), [
    (True, [('0/12', 149), ('5／12', 252), ('0/12', 355)], True),
    (True, [('0/12', 149), ('0/12', 151)], False),
    (True, [('24/9999', 149), ('12/9999', 252)], False),
    (False, [('0/12', 149), ('0/12', 252), ('0/12', 355)], False),
])
def test_rahai_requires_a_playable_board_and_distinct_normal_badge_goals(pieces, badges, expected):
    from ok import Box

    class Task(RahaiBlocksTask):
        height = 1080

    task = object.__new__(Task)
    task._playable_board = Mock(return_value=Board(0, (Piece(0, ((0, 0),), (0, 0)),)) if pieces else None)
    task.ocr = Mock(return_value=[Box(276, y, 71, 37, name=text) for text, y in badges])
    assert task._active_badge_board() == expected


@pytest.mark.parametrize(('full', 'same_stage', 'claimed', 'left', 'expected'), [
    (True, True, True, False, True),
    (False, True, True, False, False),
    (True, False, True, False, False),
    (True, True, False, False, False),
    (True, True, True, True, False),
])
def test_rahai_repeat_requires_new_badge_completion_before_claimed_detail(full, same_stage, claimed, left, expected):
    task = object.__new__(RahaiBlocksTask)
    task._stage_details = Mock(return_value=True)
    task._detail_heading = Mock(return_value='隧门尽头' if same_stage else '回转的深空')
    task._repeat_reward_checks = Mock(return_value=claimed)
    task._leave_button = Mock(return_value=left)
    assert task._cleared_repeat_detail(full, '隧门尽头') == expected


def test_rahai_detail_requires_objective_reward_and_challenge_anchors_without_title():
    from ok import Box

    task = object.__new__(RahaiBlocksTask)
    task._event_title = Mock(return_value=False)
    task._event_controls = Mock(return_value=True)
    task._challenge_button = Mock(return_value=True)

    def ocr(x, y, *_, **__):
        labels = {.125: '隧门尽头・困难', .43: '关卡目标', .48: '收集奖章', .69: '通关奖励'}
        return [Box(1318, 141, 257, 47, name=labels[y])] if y in labels else []

    task.ocr = ocr
    assert task._stage_details()
    assert task._detail_heading() == '隧门尽头'
    task._challenge_button.return_value = False
    assert not task._stage_details()


def test_rahai_skips_first_clear_reward_action_only_after_proven_repeat():
    task = object.__new__(RahaiBlocksTask)
    task._play_board = Mock(side_effect=[True, None])
    task._dismiss_reward = Mock()
    task._play_and_claim(object())
    task._dismiss_reward.assert_not_called()
    task._play_and_claim(object())
    task._dismiss_reward.assert_called_once()


def test_rahai_waits_through_late_manual_until_the_board_returns():
    task = object.__new__(RahaiBlocksTask)
    board = Board(0, (Piece(0, ((0, 0),), (0, 0)),))
    task.next_frame = Mock()
    task._reward = Mock(side_effect=[[], [], [object()]])
    task._reset_prompt = Mock(return_value=False)
    task._dismiss_help = Mock(side_effect=[True, False])
    task._playable_board = Mock(side_effect=[None, None, None, board, None, None, None])
    task._place = Mock(return_value=True)
    task._read_board = Mock(side_effect=lambda: Board(task._place.call_args.args[2].mask, ()))
    task.log_info = Mock()
    task.log_warning = Mock()
    task.sleep = Mock()

    def wait(condition, **_):
        for _ in range(2):
            if result := condition():
                return result

    task.wait_until = wait
    interaction = SimpleNamespace(clickable=Mock(return_value=True))
    task._play_board(interaction)
    task._place.assert_called_once()
    assert task._place.call_args.args[1] == board
    assert task._dismiss_help.call_count == 2


def test_rahai_accepts_reward_that_appears_after_the_next_drag_starts():
    task = object.__new__(RahaiBlocksTask)
    board = Board(0, (Piece(0, ((0, 0),), (0, 0)),))
    task.next_frame = Mock()
    task._playable_board = Mock(return_value=board)
    task._place = Mock(return_value=False)
    task._reward = Mock(return_value=[object()])
    task.sleep = Mock()
    task._play_board(SimpleNamespace(clickable=Mock(return_value=True)))
    task._place.assert_called_once()
    task.sleep.assert_not_called()


def test_second_sola_accepts_letter_close_icon_only_with_page_number():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    frame = np.full((1080, 1920, 3), 30, dtype=np.uint8)
    task._executor = SimpleNamespace(frame=frame)
    task.click = Mock()
    task._dialogue_panel = Mock(return_value=False)
    task._black_narration = Mock(return_value=False)
    page = Box(940, 956, 35, 25, name='1/1')
    assert not task._dialogue([page])
    frame[922:952, 1696:1741] = (149, 255, 205)
    assert not task._dialogue([])
    task.click.assert_not_called()
    assert task._dialogue([page])
    task.click.assert_called_once_with(.894, .872, down_time=.14, after_sleep=.6)


def test_second_sola_closes_student_card_when_both_headings_are_visible():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    title = Box(165, 119, 92, 30, name='学生证')
    section = Box(976, 498, 110, 25, name='所属组织')
    task.click = Mock()
    assert not task._student_card([title])
    assert task._resume_state([title, section])
    assert task._play_step([title, section], None)
    task.click.assert_called_once_with(.954, .068, down_time=.14, after_sleep=.65)


def test_second_sola_save_tutorial_uses_only_the_verified_empty_slot():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    title = Box(124, 56, 111, 25, name='档案管理')
    hint = Box(1002, 160, 645, 32, name='点击任一空白存档位，可保存【每周开始】时的游戏进度')
    other = Box(520, 485, 100, 32, name='暂无存档')
    empty = Box(1285, 304, 101, 34, name='暂无存档')
    task.click = Mock()
    assert not task._tutorial([title, hint, other])
    assert task._tutorial([title, hint, other, empty])
    task.click.assert_called_once_with(empty, down_time=.14, after_sleep=.65)


def test_second_sola_schedule_tries_alternate_tab_and_confirms_the_same_slot():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    task.click = Mock()
    task._tutorial = Mock(return_value=False)
    task.wait_until = lambda condition, **_: condition()
    slot = Box(488, 379, 100, 26, name='暂无安排')
    unrelated = Box(1320, 251, 120, 28, name='物资采购')
    card = Box(1320, 251, 120, 28, name='居家休息')
    wrong_row = Box(484, 284, 120, 28, name='居家休息')
    right_row = Box(484, 379, 120, 28, name='居家休息 Lv.1')
    task._read = Mock(side_effect=[[unrelated], [card], [wrong_row]])
    assert not task._schedule_activity((.832, .773), ('居家休息',), slot)
    task._read.side_effect = [[unrelated], [card], [right_row]]
    assert task._schedule_activity((.832, .773), ('居家休息',), slot)


def test_second_sola_reads_the_commission_button_in_its_own_region():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    heading = Box(742, 177, 105, 27, name='特別委托')
    conditions = Box(781, 352, 95, 25, name='接取条件')
    objective = Box(781, 644, 95, 25, name='委托目标')
    accept = Box(1209, 971, 97, 25, name='接取委托')
    task.ocr = Mock(return_value=[accept])
    assert not task._commission_offer([heading, conditions])
    task.ocr.assert_not_called()
    assert task._commission_offer([heading, conditions, objective]) is accept
    task.ocr.assert_called_once_with(.5, .85, .8, .97)


def test_second_sola_handles_the_commission_schedule_tutorial():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    task.click = Mock()
    tutorial = Box(90, 179, 692, 32, name='接取【特别委托】后，日程安排中的【课程】将被替换为【特别委托】')
    preview = Box(1081, 60, 130, 26, name='疲劳度预览')
    assert not task._tutorial([tutorial])
    assert task._tutorial([tutorial, preview])
    task.click.assert_called_once_with(.432, .195, down_time=.14, after_sleep=.65)


def test_second_sola_recognizes_wide_selected_story_choice_without_key_ocr():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080
        frame = np.zeros((height, width, 3), dtype=np.uint8)

    task = object.__new__(Task)
    task._active_date = (5, 22)
    locked = Box(1225, 525, 245, 27, name='还是尽快准备备案吧。')
    requirement = Box(1270, 613, 105, 28, name='艺术C')
    selected = Box(1082, 709, 539, 27, name='如果可信，我当然也想选择相信小克先生……')
    task.frame[666:780, 841:846] = (36, 220, 255)
    assert task._full_choice([locked, requirement, selected]) is selected


def test_second_sola_recognizes_handbook_with_overlapping_fps_text():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    title = Box(892, 211, 133, 34, name='学院手册')
    overlapped_settings = Box(1614, 60, 108, 30, name='设置利用')
    exit_button = Box(1127, 928, 109, 33, name='退出游戏')
    assert not task._settings([title, overlapped_settings])
    assert task._settings([title, overlapped_settings, exit_button]) is exit_button


def test_second_sola_leaves_a_tired_room_after_an_unresponsive_commission():
    from ok import Box

    class Task(GalGameTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    task._active_date = (7, 21)
    task._friend_levels = {}
    task._skipped_commissions = set()
    task._too_tired_rooms = set()
    room = Box(106, 180, 110, 28, name='文科教室')
    fatigue = Box(1208, 59, 65, 28, name='90%')
    invite = Box(572, 522, 128, 29, name='邀约出行')
    commission = Box(692, 633, 112, 28, name='特别委托')
    boxes = [room, fatigue, invite, commission]
    task._read = Mock(return_value=boxes)
    task.click = Mock()

    assert task._visit_location(boxes)
    task.click.assert_called_once_with(commission, after_sleep=.65)
    assert ((7, 21), '文科教室') in task._skipped_commissions

    task.click.reset_mock()
    assert task._visit_location(boxes)
    task.click.assert_called_once_with(.954, .068, after_sleep=.65)
    assert '文科教室' in task._too_tired_rooms


@pytest.mark.parametrize(('progress', 'expected'), [
    ('已击败残象：36/36', (36, 36)),
    ('已未败残象：36/36', (36, 36)),
    ('已击败残像: 47／48', (47, 48)),
    ('已击败残象：0/36', (0, 36)),
    ('未击败残象：36/36', (None, None)),
    ('已未败残象：0/0', (None, None)),
    ('已击败残象：38/36', (None, None)),
    ('已击败残象：36/36.5', (None, None)),
])
def test_cultivation_reads_verified_echo_row_progress(progress, expected):
    from ok import Box

    class Task(CultivationTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    button = Box(1676, 901, 103, 35, name='直接挑战')
    row, = task.parse_echo_rows([
        Box(883, 879, 225, 41, name='穂波市梦魇聚落'),
        button,
        Box(886, 931, 225, 27, name=progress),
    ])
    assert row.button == button
    assert (row.defeated, row.total) == expected


@pytest.mark.parametrize('same_row', [True, False])
def test_cultivation_rereads_only_the_selected_echo_row(same_row):
    from ok import Box

    class Task(CultivationTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    label = Box(883, 879, 225, 41, name='穂波市梦魇聚落')
    observed = label if same_row else Box(883, 879, 225, 41, name='其他梦魇聚落')
    button = Box(1676, 901, 103, 35, name='直接挑战')
    progress = Box(886, 931, 225, 27, name='已未败残象：36/36')
    task.ocr = Mock(side_effect=[[label, button], [observed, button, progress], [observed, button, progress]])
    task.open_cultivation = Mock()
    task.next_frame = Mock()
    task.sleep = Mock()
    task.log_info = Mock()
    task.tr = Mock(side_effect=lambda value: value)
    task.click = Mock()
    task.get_task_by_class = Mock()
    task.scroll_relative = Mock()

    if same_row:
        assert task.farm_nightmare_row() is False
        assert task.ocr.call_count == 2
    else:
        with pytest.raises(CultivationError, match='未确认养成聚落'):
            task.farm_nightmare_row()
        assert task.ocr.call_count == task.READ_ATTEMPTS
    task.open_cultivation.assert_called_once()
    task.get_task_by_class.assert_not_called()
    task.click.assert_not_called()
    task.scroll_relative.assert_not_called()


@pytest.mark.parametrize('scene', ['verified', 'wrong_target', 'not_cleared', 'native_failure', 'standalone'])
def test_cultivation_nest_handoff_verifies_current_target(scene):
    from ok import Box

    class Task(CultivationTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    button = Box(1676, 883, 100, 34, name='直接挑战')
    before = EchoRow('nightmare', '穂波市梦魔聚落', button, 0, 36)
    after = EchoRow('nightmare', '另一处聚落' if scene == 'wrong_target' else before.name,
                    button, 30 if scene == 'not_cleared' else 36, 36)
    task.find_echo_row = Mock(side_effect=[before, after])
    task.ensure_main = Mock()
    task.tr = Mock(side_effect=lambda value: value)
    task.log_info = Mock()
    task.info_set = Mock()
    legacy = Mock()
    task.get_task_by_class = Mock(return_value=legacy)
    channel = Mock()
    channel.request.return_value = {'handled': scene != 'native_failure'}
    task._executor = SimpleNamespace(interaction=SimpleNamespace(
        native_channel=None if scene == 'standalone' else channel))

    if scene in {'verified', 'standalone'}:
        assert task.farm_nightmare_row()
        task.info_set.assert_called_once_with('养成聚落', '36/36')
    else:
        with pytest.raises(CultivationError, match='未确认'):
            task.farm_nightmare_row()
        task.info_set.assert_not_called()

    if scene == 'standalone':
        channel.request.assert_not_called()
        legacy.combat_nest.assert_called_once()
        assert legacy.combat_nest.call_args.args[0].box == button
    else:
        channel.request.assert_called_once_with('script_builtin', task='CultivationNightmareNest',
                                                x=1726 / 1920, y=900 / 1080, name=before.name)
        task.get_task_by_class.assert_not_called()
    if scene == 'native_failure':
        assert task.find_echo_row.call_count == 1
        task.ensure_main.assert_not_called()


@pytest.mark.parametrize('scene', ['same_row', 'shifted_crop', 'different_target', 'wrong_row',
                                   'ambiguous_button', 'no_stamina'])
def test_cultivation_tacet_rechecks_visible_row_without_reopening(scene):
    from ok import Box

    class Task(CultivationTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    target = '无光之森无音区'
    first_button = Box(1676, 913, 103, 35, name='直接挑战')
    old = EchoRow('tacet', target, first_button)
    current_button = Box(1676, 908 if scene == 'shifted_crop' else 913, 103, 35, name='直接挑战')
    label = Box(886, 908 if scene == 'shifted_crop' else 913, 219, 35,
                name='烬心域无音区' if scene == 'different_target' else target)
    boxes = [label, Box(1676, 699, 103, 35, name='直接挑战')]
    if scene != 'wrong_row':
        boxes.append(current_button)
    if scene == 'ambiguous_button':
        boxes.append(Box(1660, 920, 103, 35, name='直接挑战'))
    task.next_frame = Mock()
    task.ocr = Mock(return_value=boxes)
    task.tr = Mock(side_effect=lambda value: value)
    task.find_echo_row = Mock(return_value=old)
    task.open_cultivation = Mock()
    task.read_current_stamina = Mock(return_value=59 if scene == 'no_stamina' else 200)
    task.start_selected_challenge = Mock()
    task.click = Mock()
    task.fight = Mock()
    task.claim_reward = Mock(return_value=200)
    task.read_remaining_stamina = Mock(return_value=140)
    task.info_incr = Mock()
    task.restart_challenge = Mock()
    task.leave_challenge = Mock()

    if scene in {'same_row', 'shifted_crop'}:
        assert task.farm_tacet_row(claim_limit=1) == 60
        task.click.assert_called_once_with(current_button, after_sleep=1)
        task.start_selected_challenge.assert_called_once()
        task.fight.assert_called_once()
        task.claim_reward.assert_called_once()
        task.leave_challenge.assert_called_once()
        assert task.click.call_args.args[0] is current_button
    else:
        if scene == 'no_stamina':
            assert task.farm_tacet_row(claim_limit=1) == 0
            task.ocr.assert_not_called()
        else:
            with pytest.raises(CultivationError):
                task.farm_tacet_row(claim_limit=1)
        task.click.assert_not_called()
        task.claim_reward.assert_not_called()
    task.find_echo_row.assert_called_once_with('tacet')
    task.open_cultivation.assert_not_called()
    task.restart_challenge.assert_not_called()


def test_cultivation_skips_complete_and_exhausted_rows():
    ascension, skill = CultivationTask.MATERIALS
    task = object.__new__(CultivationTask)
    task.goals = [MaterialGoal('突破', 2, 3, ascension), MaterialGoal('技能', 0, 3, skill, 0)]
    assert task.pending_materials() == [ascension]
    task.goals[0].owned = 3
    assert task.pending_materials() == []


def test_cultivation_skips_missing_row_only_when_material_section_is_visible():
    task = object.__new__(CultivationTask)
    task.has_material_rows = Mock(return_value=True)
    ascension, skill = CultivationTask.MATERIALS
    task.ocr = Mock(return_value=[SimpleNamespace(name='武器与技能素材'),
                                  SimpleNamespace(name=skill),
                                  SimpleNamespace(name='声骸培养')])
    row = task.read_target_row(ascension)
    assert row.material_type == ascension and row.quantities == []
    task.ocr.return_value.pop()
    assert task.read_target_row(ascension) is None


@pytest.fixture
def cultivation_skill_row():
    from ok import Box

    class Task(CultivationTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    weekly = Box(765, 439, 301, 30, name='本周剩余可收取次数：3/3')
    quantity = Box(1476, 457, 36, 25, name='0/5')
    challenge = Box(1674, 417, 103, 35, name='直接挑战')
    boxes = [
        Box(764, 270, 188, 28, name='武器与技能素材'),
        Box(1467, 308, 43, 25, name='0/17'),
        Box(1676, 266, 103, 37, name='直接挑战'),
        Box(761, 398, 165, 34, name='技能升级材料'),
        weekly,
        quantity,
        challenge,
        Box(764, 568, 189, 31, name='武器与技能素材'),
        Box(1365, 607, 33, 25, name='0/3'),
        Box(1664, 564, 59, 39, name='前往'),
    ]

    def read_ocr(x=0, y=0, to_x=1, to_y=1, **_):
        visible = [box for box in boxes
                   if x <= box.center()[0] / task.width <= to_x
                   and y <= box.center()[1] / task.height <= to_y]
        # PP-OCR misses the inventory digits in the original 883×70 mixed crop.
        if x < .5 and y >= .39 and to_y <= .461 and quantity in visible:
            visible.remove(quantity)
        return visible

    task.ocr = Mock(side_effect=read_ocr)
    task.tr = Mock(side_effect=lambda value: value)
    task.click = Mock()
    task.start_selected_challenge = Mock()
    task.wait_in_team_and_world = Mock()
    task.teleport_timeout = 100
    return task, boxes, quantity, challenge


def test_cultivation_reads_inventory_and_quota_from_the_same_material_row(cultivation_skill_row):
    task, boxes, quantity, _ = cultivation_skill_row
    material = CultivationTask.WEEKLY_MATERIAL
    row = task.read_target_row(material)
    assert row.y == pytest.approx(415 / 1080)
    assert row.weekly_left == 3
    assert row.quantities == [(quantity, (0, 5))]
    task.click.assert_not_called()

    boxes.remove(quantity)
    assert task.read_target_row(material) is None


@pytest.mark.parametrize('status', ['unique', 'missing', 'ambiguous'])
def test_cultivation_only_clicks_the_verified_material_challenge(cultivation_skill_row, status):
    from ok import Box

    task, boxes, _, challenge = cultivation_skill_row
    if status == 'missing':
        boxes.remove(challenge)
    elif status == 'ambiguous':
        boxes.append(Box(1577, 422, 89, 31, name='直接挑战'))

    if status == 'unique':
        task.enter_challenge(CultivationTask.WEEKLY_MATERIAL)
        assert task.click.call_count == 1
        assert task.click.call_args.args[0] is challenge
        task.start_selected_challenge.assert_called_once()
    else:
        with pytest.raises(CultivationError):
            task.enter_challenge(CultivationTask.WEEKLY_MATERIAL)
        task.click.assert_not_called()
        task.start_selected_challenge.assert_not_called()


@pytest.mark.parametrize('scene', ['template', 'team', 'details', 'only_start', 'only_solo',
                                   'wrong_row', 'duplicate_start', 'details_stays_open'])
def test_cultivation_distinguishes_challenge_screens(scene):
    from ok import Box

    class Task(CultivationTask):
        width = 1920
        height = 1080

    task = object.__new__(Task)
    start = Box(1585, 979, 133, 30, name='开启挑战')
    quick = Box(1270, 979, 130, 30, name='快速编队')
    solo = Box(1480, 968, 118, 30, name='单人挑战')
    reward = Box(1228, 718, 96, 28, name='奖励预览')
    team = [start, quick]
    details = [solo, reward]
    initial = {
        'template': [], 'team': team, 'details': details, 'only_start': [start],
        'only_solo': [solo], 'wrong_row': [start, Box(1270, 941, 130, 27, name='快速编队')],
        'duplicate_start': team + [Box(1630, 938, 130, 26, name='开启挑战')],
        'details_stays_open': details,
    }[scene]
    visible = initial

    def read_ocr(x, y, right, bottom, **_):
        return [box for box in visible if x <= box.center()[0] / task.width <= right
                and y <= box.center()[1] / task.height <= bottom]

    def click(box, **_):
        nonlocal visible
        if box is solo and scene == 'details':
            visible = team

    task.ocr = Mock(side_effect=read_ocr)
    task.click = Mock(side_effect=click)
    task.find_one = Mock(return_value=start if scene == 'template' else None)
    task.wait_until = Mock(side_effect=lambda check, **_: check())
    task.wait_click_skip_dialog_confirm = Mock()
    task.wait_in_team_and_world = Mock()
    task.teleport_timeout = 100
    task.tr = Mock(side_effect=lambda value: value)

    if scene in {'template', 'team', 'details'}:
        task.start_selected_challenge()
        expected = [solo, start] if scene == 'details' else [start]
        assert [call.args[0] for call in task.click.call_args_list] == expected
        task.wait_click_skip_dialog_confirm.assert_called_once()
        task.wait_in_team_and_world.assert_called_once_with(time_out=100)
    else:
        with pytest.raises(CultivationError):
            task.start_selected_challenge()
        expected = [solo] if scene == 'details_stays_open' else []
        assert [call.args[0] for call in task.click.call_args_list] == expected
        task.wait_in_team_and_world.assert_not_called()


def test_cultivation_requires_verified_single_claim():
    task = object.__new__(CultivationTask)
    task.read_claim_cost = Mock(return_value=None)
    task.sleep = Mock()
    task.click = Mock()
    task.click_dialog_right_button = Mock()
    task.ocr = Mock(side_effect=[[], []])
    with pytest.raises(CultivationError, match='单倍领取'):
        task.confirm_single_claim()
    task.click.assert_not_called()
    task.click_dialog_right_button.assert_not_called()

    task.read_claim_cost.return_value = 60
    task.confirm_single_claim()
    task.click_dialog_right_button.assert_called_once()


def test_cultivation_retains_open_page_with_echo_section_below_material_rows():
    from ok import Box

    task = object.__new__(CultivationTask)
    task.ocr = Mock(side_effect=[
        [Box(282, 149, 115, 37, name='培养目标'),
         Box(764, 139, 187, 29, name='武器与技能素材')],
        [Box(934, 574, 115, 36, name='声骸培养'),
         Box(1662, 576, 103, 36, name='切换方案')],
    ])
    task.openF2Book = Mock()
    task.click = Mock()

    task.open_cultivation()

    task.openF2Book.assert_not_called()
    task.click.assert_not_called()


def test_cultivation_requires_a_section_heading_to_confirm_the_page():
    from ok import Box

    task = object.__new__(CultivationTask)
    task.page_headers = Mock(return_value={'培养目标'})
    task.ocr = Mock(return_value=[Box(1662, 576, 103, 36, name='切换方案')])

    assert not task.is_cultivation_page()
