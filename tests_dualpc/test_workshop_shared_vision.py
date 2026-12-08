from types import SimpleNamespace
from unittest.mock import Mock

import pytest

from src import text_white_color
from src.combat.CombatCheck import CombatCheck
from src.task.BaseCombatTask import BaseCombatTask
from src.task.BaseWWTask import BaseTask, BaseWWTask
from workshop.bridge.native_io import install_native_io


def make_task(read):
    reader = SimpleNamespace(read_combat_vision=read)
    capture = SimpleNamespace(reader=reader)
    manager = SimpleNamespace(capture_method=capture)
    return SimpleNamespace(frame=object(), executor=SimpleNamespace(device_manager=manager))


def test_unknown_shared_concerto_does_not_fall_back_to_local_color():
    task = make_task(Mock(return_value={'index': 0, 'value': None}))
    task.get_con_box = Mock(side_effect=AssertionError('unexpected independent reading'))
    assert BaseCombatTask.get_current_con(task) == 0
    task.get_con_box.assert_not_called()


def test_shared_skill_white_keeps_author_palette_and_custom_crop(monkeypatch):
    class Task(BaseWWTask):
        def __init__(self):
            self.read = Mock(return_value={'box_liberation': .17})
            self.box = SimpleNamespace(name='box_liberation', x=10, y=20, width=20, height=10)

        def get_box_by_name(self, name):
            return self.box

        def draw_boxes(self, name, box):
            pass

    monkeypatch.setattr('src.task.BaseWWTask.read_native_combat_vision', lambda task, group: task.read(group))
    fallback = Mock(return_value=.03)
    monkeypatch.setattr(BaseTask, 'calculate_color_percentage', fallback)
    task = Task()
    assert task.calculate_color_percentage(text_white_color, task.box) == .17
    assert task.calculate_color_percentage({'r': (200, 255)}, task.box) == .03
    cropped = SimpleNamespace(**vars(task.box))
    cropped.width = 5
    assert task.calculate_color_percentage(text_white_color, cropped) == .03
    task.read.assert_called_once_with('skill_white')


@pytest.mark.parametrize('locked, health', [(True, False), (False, True)])
def test_host_combat_evidence_prevents_false_python_end(locked, health):
    samples = {'target': {'locked': locked, 'sequence': '1'},
               'health': {'visible': health, 'sequence': '1'}}
    task = make_task(samples.get)
    task.in_liberation = False
    task._in_combat = True
    task._native_vision = {'shared_combat_vision': True, 'desktop': True}
    task._native_last_combat_observation = None
    task.combat_end_condition = Mock(return_value=True)
    task.scene = SimpleNamespace(in_combat=lambda: None, set_in_combat=Mock(return_value=True))
    assert CombatCheck.do_check_in_combat(task, False) is True
    task.combat_end_condition.assert_not_called()
    assert task._native_last_combat_observation[0] == '1'


def test_combined_observation_uses_one_python_bridge_query():
    read = Mock(return_value={'locked': False, 'visible': True, 'sequence': '23'})
    task = make_task(read)
    task.in_liberation = False
    task._in_combat = True
    task._native_vision = {'shared_combat_vision': True, 'shared_battle_observation': True}
    task._native_last_combat_observation = None
    task.scene = SimpleNamespace(in_combat=lambda: None, set_in_combat=lambda: True)
    assert CombatCheck.do_check_in_combat(task, False)
    read.assert_called_once_with('battle')


def test_unchanged_frame_cannot_extend_combat_grace(monkeypatch):
    clock = [10.]
    monkeypatch.setattr('src.combat.CombatCheck.time.monotonic', lambda: clock[0])
    samples = {'target': {'locked': True, 'sequence': '1'},
               'health': {'visible': False, 'sequence': '2'}}
    task = make_task(samples.get)
    task.in_liberation = False
    task._in_combat = True
    task._native_vision = {'shared_combat_vision': True}
    task._native_last_combat_observation = None
    task.is_cloud_game = lambda: False
    task.get_current_char = lambda: None
    task.scene = SimpleNamespace(in_combat=lambda: None, set_in_combat=lambda: True)
    assert CombatCheck.do_check_in_combat(task, False)
    clock[0] = 10.8
    assert CombatCheck.do_check_in_combat(task, False)
    samples['target'] = {'locked': False, 'sequence': '2'}
    clock[0] = 11.0
    assert CombatCheck.do_check_in_combat(task, False) is False


def test_cooldown_uses_native_result_with_current_freezes():
    skills = {'index': 1, 'highlighted': {'liberation': .6},
              'cooldowns': {'1': {'liberation': 3.75}}}
    read = Mock(side_effect=lambda group, *_: {'skills': skills, 'concerto': {'value': .75}}[group])
    task = make_task(read)
    task.freeze_durations = [(198., 1.25, .1)]
    task.time_elapsed_accounting_for_freeze = Mock()
    task.refresh_cd = Mock()
    assert BaseCombatTask.get_cd(task, 'liberation') == 3.75
    read.assert_called_once_with('skills', task.freeze_durations)
    task.time_elapsed_accounting_for_freeze.assert_not_called()
    task.refresh_cd.assert_not_called()
    assert BaseCombatTask.box_highlighted(task, 'liberation') == 1
    assert BaseCombatTask.get_current_con(task) == .75


def test_workshop_retries_same_slot_only_after_fresh_observations(monkeypatch):
    frames = [(10, 0), (10, 0), (10, 0), (11, 0), (11, 0), (12, 0),
              (13, 1), (13, 1), (14, 1)]
    step, sent = 0, []
    monkeypatch.setattr('src.task.BaseCombatTask.time.time', lambda: 20 + step * .3)
    task = make_task(Mock())
    reader = task.executor.device_manager.capture_method.reader
    reader.sequence = str(frames[0][0])
    reader.mark_switch = Mock()

    def verify(target, size, last, first, *, arrival=True):
        frame, actor = frames[step]
        assert target == actor and size == 3
        state = 0 if frame <= int(last) else 2 if int(first) > int(last) and frame > int(first) else 1
        return {'state': state, 'sequence': str(frame)}

    def advance():
        nonlocal step
        step += 1
        reader.sequence = str(frames[step][0])

    reader.verify_switch = verify
    previous = SimpleNamespace(index=0, char_type='old', get_current_con=lambda: 0.,
                               is_con_full=lambda: step > 0, is_main_dps=True, f_break=Mock(),
                               switch_out=Mock(), last_switch_time=20.)
    target = SimpleNamespace(index=1, char_type='new', wait_switch=lambda: False, is_main_dps=True,
                             is_current_char=False, has_intro=False, has_sub_dps_intro=False)
    task._native_vision = {'shared_combat_vision': True, 'shared_switch_confirmation': True}
    task._choose_switch_target = Mock(return_value=target)
    task._apply_intro_flags = Mock()
    task.update_lib_portrait_icon = Mock()
    task.check_combat = Mock()
    task.in_team = lambda: (True, frames[step][1], 2 if step == 2 else 3)
    task.next_frame = advance
    task.send_key = lambda key, **_: sent.append((key, reader.sequence))
    post_action = Mock()

    BaseCombatTask.switch_next_char(task, previous, post_action)

    assert sent == [(2, '10'), (2, '12')]
    task._choose_switch_target.assert_called_once()
    post_action.assert_called_once_with(target, False)
    assert reader.sequence == '14' and target.is_current_char


@pytest.mark.parametrize('state', [True, False, None])
def test_workshop_only_uses_liberation_when_shared_sample_confirms_it(state):
    task = make_task(Mock(return_value={'states': {'liberation': state}}))
    task._native_vision = {'shared_switch_confirmation': True}
    task.in_liberation = False
    assert BaseCombatTask.available(task, 'liberation') is (state is True)


def test_reader_rejects_mismatched_frame_and_caches_current_group(monkeypatch):
    import dualpc.capture
    import dualpc.controllers
    import dualpc.device
    import dualpc.interaction

    for module, attr in ((dualpc.capture, 'CaptureReader'), (dualpc.device, 'CaptureReader'),
                         (dualpc.controllers, 'create_controller'), (dualpc.interaction, 'create_controller')):
        monkeypatch.setattr(module, attr, getattr(module, attr))
    frames = iter(('1', '2', '2', '3'))
    metadata = {'width': 2, 'height': 2, 'stride': 6, 'size': 12,
                'format': 'RGB3', 'shared_combat_vision': True}
    channel = SimpleNamespace(
        state={}, frame=lambda: (dict(metadata, sequence=next(frames)), bytes(12)),
        request=Mock(side_effect=[{'sequence': '2', 'locked': True},
                                 {'sequence': '2', 'locked': False},
                                 {'sequence': '3', 'locked': True}]))
    install_native_io(channel)
    reader = dualpc.capture.CaptureReader(SimpleNamespace(crop=None, output_width=2, output_height=2))
    reader._closed = False
    reader.get_frame()
    assert reader.read_combat_vision('target') is None
    reader.get_frame()
    assert reader.read_combat_vision('target')['locked'] is False
    reader.get_frame()
    assert reader.read_combat_vision('target')['locked'] is False
    assert channel.request.call_count == 2
    reader.get_frame()
    assert reader.read_combat_vision('target')['locked'] is True
    assert channel.request.call_count == 3
    channel.request.reset_mock(side_effect=True)
    channel.request.side_effect = [{'sequence': '3', 'cooldowns': {}}, {'sequence': '3', 'cooldowns': {}}]
    reader.read_combat_vision('skills')
    reader.read_combat_vision('skills')
    reader.read_combat_vision('skills', [(0., 1.2, .1)])
    reader.read_combat_vision('skills', [(0., 1.2, .1)])
    assert channel.request.call_count == 2
    assert channel.request.call_args.kwargs['freezes'][0]['duration'] == 1.2


def test_native_controller_tracks_held_input_when_browser_state_omits_it():
    import dualpc.controllers
    from dualpc.settings import BoxSettings

    channel = SimpleNamespace(state={}, request=Mock(side_effect=[
        {'box': {'connected': True, 'absolute': True, 'keyboard': True}},
        {}, {}, {},
    ]))
    install_native_io(channel)
    client = dualpc.controllers.create_controller(BoxSettings(protocol='browser', dry_run=True))
    try:
        client.connect()
        client.key(4, True)
        client.key(0xE1, True)
        client.button('left', True)
        assert client.keys == {4}
        assert client.modifiers == 2
        assert client.buttons == 1
    finally:
        client.close(release=False)
