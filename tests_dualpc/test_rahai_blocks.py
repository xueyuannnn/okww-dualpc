from types import SimpleNamespace

import numpy as np
import pytest

from ok import Box
from src.task.RahaiBlocksTask import RahaiBlocksTask
from src.task.rahai_blocks import (
    BOARD_X, BOARD_Y, CELL, HEIGHT, TILE, TRAY_X, WIDTH, Board, Move, Piece, _read_piece,
    clear_lines, preview_matches,
)


def test_line_highlight_does_not_hide_fixed_tiles_in_a_valid_preview():
    board = Board(1, (), fixed=1)
    move = Move(0, 0, 0, 1, ((0, 0),), 2)
    frame = np.zeros((HEIGHT, WIDTH, 3), dtype=np.uint8)
    y = round(BOARD_Y + .5 * CELL)

    def paint(column, color):
        x = round(BOARD_X + (column + .5) * CELL)
        frame[y - 45:y + 45, x - 45:x + 45] = color

    paint(0, (162, 162, 162))
    paint(1, (96, 230, 255))
    assert preview_matches(frame, board, move)
    paint(1, (0, 0, 0))
    paint(2, (96, 230, 255))
    assert not preview_matches(frame, board, move)


def test_neutral_cursor_touching_a_five_tile_piece_does_not_change_its_shape():
    frame = np.zeros((HEIGHT, WIDTH, 3), dtype=np.uint8)
    x, y = round(TRAY_X), 975
    for row in range(-2, 3):
        cy = round(y + row * TILE)
        frame[cy - 18:cy + 18, x - 18:x + 18] = (220, 200, 55)
    frame[y:y + 16, x + 15:x + 47] = (230, 230, 230)

    piece = _read_piece(frame, 3, y)

    assert piece.cells == tuple((0, row) for row in range(5))


def test_score_challenge_reads_standalone_score_only_with_settlement_goal():
    score = Box(254, 149, 93, 37, name="12080")
    goal = Box(120, 286, 327, 33, name="达到9999分结算可得首通奖励")
    task = SimpleNamespace(ocr=lambda *args, **kwargs: [goal] if args else [score])
    assert RahaiBlocksTask._score(task) == (12080, 9999)
    task.ocr = lambda *args, **kwargs: [] if args else [score]
    assert RahaiBlocksTask._score(task) is None


def test_close_score_result_only_after_reaching_the_goal():
    marker = Box(869, 938, 182, 30, name="点击空白区域关闭")
    actions = []
    task = SimpleNamespace(
        ocr=lambda *_, match: [marker],
        click=lambda box, **kwargs: actions.append(box),
        wait_until=lambda condition, **kwargs: condition(),
        _reward=lambda: True,
        log_info=lambda _: None,
    )
    with pytest.raises(RuntimeError, match="9999"):
        RahaiBlocksTask._finish_score_result(task, 9998)
    assert not actions

    RahaiBlocksTask._finish_score_result(task, 23515)
    assert actions == [marker]


def test_reset_prompt_requires_the_round_reset_message():
    prompt = Box(720, 484, 455, 29, name="空间不足，是否回到本轮初始状态？")
    other = Box(720, 484, 455, 29, name="确认离开本轮挑战？")

    def ocr(*_, match):
        return [box for box in (prompt, other) if match.search(box.name)]

    assert RahaiBlocksTask._reset_prompt(SimpleNamespace(ocr=ocr)) == [prompt]


def test_scroll_detects_a_new_stage_at_the_same_position():
    previous = [(Box(220, 209, 115, 30, name="回转的深空"), Box(220, 440, 75, 25, name="已通关"))]
    current = [(Box(220, 209, 115, 30, name="深埋于地心"), Box(220, 440, 75, 25, name="进行中(1/2)"))]
    swipes = []
    interaction = SimpleNamespace(clickable=lambda: True, swipe=lambda *args: swipes.append(args))
    task = SimpleNamespace(width=1920, height=1080, sleep=lambda _: None, _stage_list=lambda: current,
                           wait_until=lambda condition, **_: condition())
    task._swipe_stage_list = RahaiBlocksTask._swipe_stage_list.__get__(task)

    assert RahaiBlocksTask._scroll_stages(task, interaction, 1, previous) == (current, True)
    assert RahaiBlocksTask._scroll_stages(task, interaction, 1, current) == (current, False)
    assert len(swipes) == 2
    assert all(0 < x - target_x < task.width / 3 for x, _, target_x, _, _ in swipes)


def test_single_difficulty_stage_starts_without_selecting_a_difficulty_tab():
    actions = []
    title = Box(1330, 586, 165, 30, name="向天空瞭望")
    start = Box(1200, 900, 100, 40, name="开始挑战")

    def click(*args, **kwargs):
        actions.append(args)

    task = SimpleNamespace(
        click=click,
        wait_until=lambda condition, **kwargs: condition(),
        _open_stage=lambda interaction, stage, completed, total: actions.append(
            ("open", stage, completed, total)),
        _detail_heading=lambda: "向天空瞭望",
        ocr=lambda *args, **kwargs: [Box(0, 0, 1, 1, name="ok")],
        _challenge_button=lambda: start,
        _stage_details=lambda: False,
        _ready_board=lambda: True,
        next_frame=lambda: None,
        log_info=lambda _: None,
        _play_and_claim=lambda _, score_mode, stage_name=None: actions.append(
            ("play", score_mode, stage_name)),
    )

    RahaiBlocksTask._challenge(task, None, title, 0, 1)

    assert actions[0] == ("open", "向天空瞭望", 0, 1)
    assert actions[1][0] is start
    assert actions[2] == ("play", True, "向天空瞭望")
    assert not any(len(action) > 1 and action[0] == .085 for action in actions)


def test_restart_on_reward_continues_scanning_after_dismissing_it():
    actions = []
    finished = [(Box(220, 209, 115, 30, name="深埋于地心"), Box(220, 440, 75, 25, name="已通关"))]
    task = SimpleNamespace(
        frame=np.zeros((90, 160, 3), dtype=np.uint8),
        hwnd=SimpleNamespace(exists=True),
        executor=SimpleNamespace(interaction=SimpleNamespace(clickable=lambda: True)),
        ocr=lambda *_, match: match == "点击空白处继续",
        _stage_list=lambda: [],
        _reward=lambda: True,
        _dismiss_reward=lambda: actions.append("dismiss"),
        _return_to_list=lambda: finished,
        _first_page=lambda _, stages: stages,
        _scroll_stages=lambda _, direction, stages: (stages, False),
        log_info=lambda _, **kwargs: actions.append("finished"),
        next_frame=lambda: None,
    )

    RahaiBlocksTask.run(task)

    assert actions == ["dismiss", "finished"]


def test_reset_round_takes_an_alternate_move_if_the_initial_board_repeats(monkeypatch):
    piece = Piece(0, ((0, 0),), (1800, 450))
    initial = Board(0, (piece,))
    first = Move(0, 0, 0, 0, piece.cells, 1)
    alternate = Move(0, 0, 0, 1, piece.cells, 2)
    expected_first, _ = clear_lines(initial.mask | first.mask, initial.fixed)
    expected_alternate, _ = clear_lines(initial.mask | alternate.mask, initial.fixed)
    first_board = Board(expected_first, (), initial.fixed)
    alternate_board = Board(expected_alternate, (), initial.fixed)
    confirm = Box(1231, 664, 60, 29, name="确认")
    sent = []
    moves = []
    board_reads = iter((initial, None, None))
    retry_boards = iter((initial,))
    read_boards = iter((first_board, alternate_board))
    states = iter((("reset", None), ("reward", None)))

    def choose(board, excluded):
        assert board == initial
        return alternate if (first.slot, first.mask) in excluded else first

    monkeypatch.setattr("src.task.RahaiBlocksTask.choose_move", choose)

    def wait(condition, time_out, **_):
        if condition.__name__ == "outcome":
            return next(states)
        if time_out == 8:
            return next(retry_boards)
        return None

    task = SimpleNamespace(
        _playable_board=lambda: next(board_reads),
        _cleared_repeat_detail=lambda *_: False,
        _read_board=lambda: next(read_boards),
        _place=lambda _, board, move: moves.append(move) or True,
        ocr=lambda *_, match: [confirm] if match.search(confirm.name) else [],
        click=lambda box, **_: sent.append(box),
        log_info=lambda _: None,
        next_frame=lambda: None,
        sleep=lambda _: None,
        wait_until=wait,
    )
    task._retry_round = lambda: RahaiBlocksTask._retry_round(task)
    RahaiBlocksTask._play_board(task, SimpleNamespace(clickable=lambda: True))
    assert moves == [first, alternate]
    assert sent == [confirm]
