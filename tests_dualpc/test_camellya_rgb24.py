"""Shared colour-profile layer: every mode, every team, every character."""

import json
import logging
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import cv2
import numpy as np

from ok.util.color import (
    _DEFAULT_RGB24_RULES,
    color_range_to_bound,
    set_color_rules,
    set_rgb24_card,
)
from src.char.Camellya import (
    Camellya,
    camellya_budding_forte_color,
    camellya_forte_color,
    camellya_red_color,
)

REPO = Path(__file__).resolve().parents[1]
PROFILE_FILE = REPO / 'native/resources/color-profiles.json'


class _Box:
    def __init__(self, image):
        self.image = image

    def crop_frame(self, _frame):
        return self.image.copy()


def _ring_frame(color=(178, 45, 227)):
    image = np.zeros((70, 70, 3), dtype=np.uint8)
    mask = np.zeros((70, 70), dtype=np.uint8)
    cv2.circle(mask, (35, 35), 35, 255, -1)
    cv2.circle(mask, (35, 35), 27, 0, -1)
    image[mask > 0] = color
    return image


def _char(frame=None, vision=None):
    char = Camellya.__new__(Camellya)
    frame = _ring_frame() if frame is None else frame
    char.task = SimpleNamespace(
        _native_vision=vision or {},
        box_of_screen_scaled=Mock(return_value=_Box(frame)),
        frame=frame,
    )
    char.logger = logging.getLogger('test_color_profile')
    return char


def _reset():
    set_color_rules(None)


def test_standard_profile_returns_original_bounds_for_every_range():
    _reset()
    for color in (camellya_red_color, camellya_forte_color, camellya_budding_forte_color,
                  {'r': (10, 20), 'g': (30, 40), 'b': (50, 60)}):
        low, high = color_range_to_bound(color)
        assert tuple(low) == (color['b'][0], color['g'][0], color['r'][0])
        assert tuple(high) == (color['b'][1], color['g'][1], color['r'][1])
    _reset()


def test_disabled_profile_is_a_no_op():
    set_color_rules({'enabled': False, 'overrides': {'168,71,234,179,82,245': [0, 0, 0, 1, 1, 1]}})
    assert tuple(color_range_to_bound(camellya_red_color)[0]) == (168, 71, 234)
    _reset()


def test_shipped_profile_covers_rgb24_and_all_modes():
    config = json.loads(PROFILE_FILE.read_text('utf-8'))
    assert config['auto']['rgb24_card'] == 'rgb24_card'
    assert config['auto']['default'] == 'standard'
    assert config['profiles']['standard']['enabled'] is False
    rules = config['profiles']['rgb24_card']
    set_color_rules(rules)
    try:
        # Registered ranges: exact calibrated overrides.
        assert tuple(color_range_to_bound(camellya_red_color)[0]) == (160, 25, 215)
        assert tuple(color_range_to_bound(camellya_forte_color)[0]) == (100, 20, 185)
        assert tuple(color_range_to_bound(camellya_budding_forte_color)[0]) == (150, 140, 205)
        # Unregistered range of ANY other character/team: generic tolerance.
        low, high = color_range_to_bound({'r': (100, 120), 'g': (60, 80), 'b': (40, 60)})
        assert tuple(low) == (28, 46, 90)
        assert tuple(high) == (72, 94, 130)
    finally:
        _reset()


def test_imported_team_copy_uses_the_same_central_resolution():
    """A custom team ships its own Camellya.py but calls color_range_to_bound."""
    set_rgb24_card(True)
    try:
        low, high = color_range_to_bound(camellya_red_color)
        assert tuple(low) == (160, 25, 215)
        assert tuple(high) == (215, 75, 255)
    finally:
        _reset()


def test_end_to_end_ephemeral_ready_on_measured_rgb24_ring():
    _reset()
    assert not _char().ephemeral_ready()
    set_rgb24_card(True)
    try:
        assert _char().ephemeral_ready()
    finally:
        _reset()


def test_neutral_ring_does_not_false_positive():
    set_rgb24_card(True)
    try:
        assert not _char(frame=_ring_frame((190, 190, 190))).ephemeral_ready()
    finally:
        _reset()


def test_ephemeral_cast_is_bounded_when_indicator_never_clears():
    char = _char()
    char.check_combat = Mock()
    char.send_resonance_key = Mock()
    char.sleep = Mock()
    char.ephemeral_ready = Mock(return_value=True)
    clock = iter([1000.0 + i * 0.1 for i in range(200)])
    with patch('src.char.Camellya.time.time', side_effect=lambda: next(clock)):
        char.ephemeral_cast()
    assert char.send_resonance_key.call_count <= 81
    assert char.sleep.call_args_list[-1].args[0] == 1.1


def test_default_and_shipped_overrides_are_consistent():
    shipped = json.loads(PROFILE_FILE.read_text('utf-8'))['profiles']['rgb24_card']['overrides']
    assert shipped == _DEFAULT_RGB24_RULES['overrides']
