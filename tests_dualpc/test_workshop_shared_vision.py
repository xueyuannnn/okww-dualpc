from types import SimpleNamespace
from unittest.mock import Mock

import pytest

from src.combat.CombatCheck import CombatCheck
from src.task.BaseCombatTask import BaseCombatTask
from workshop.bridge.native_io import install_native_io


def make_task(read):
    reader = SimpleNamespace(read_combat_vision=read)
    capture = SimpleNamespace(reader=reader)
    manager = SimpleNamespace(capture_method=capture)
    return SimpleNamespace(frame=object(), executor=SimpleNamespace(device_manager=manager))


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
