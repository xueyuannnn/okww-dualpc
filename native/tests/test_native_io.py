import sys
from pathlib import Path

import cv2
import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "workshop" / "bridge"))
from native_io import decode_frame


@pytest.mark.parametrize('enabled', [True, False])
def test_retired_game_region_setting_is_ignored_and_removed_on_save(tmp_path, enabled):
    import json
    from dualpc.settings import Settings

    settings = Settings()
    settings.capture.source = 'desktop'
    settings.kmbox.protocol = 'sendinput'
    path = tmp_path / 'dualpc.json'
    settings.save(path)
    saved = json.loads(path.read_text(encoding='utf-8'))
    saved['capture']['auto_game_region'] = enabled
    path.write_text(json.dumps(saved), encoding='utf-8')
    loaded = Settings.load(path)
    assert loaded.capture.source == 'desktop'
    assert not hasattr(loaded.capture, 'auto_game_region')
    loaded.save(path)
    assert 'auto_game_region' not in json.loads(path.read_text(encoding='utf-8'))['capture']
    assert Settings.load(path) == loaded


def test_native_host_original_local_mode_skips_empty_kmbox_validation(tmp_path):
    import json
    from dualpc.settings import Settings

    # Mirrors C++ Config::defaults() when user selects original single-PC mode
    # (WGC + PostMessage) without ever configuring KMBox Net.
    raw = {
        "capture": {
            "source": "desktop",
            "local_backend": "DXGI",
            "recognition_mode": "local",
            "local_fps": 60,
            "crop": [10, 10, 1280, 720],
            "output_width": 1920,
            "output_height": 1080,
            "stale_after": 0.15,
        },
        "kmbox": {
            "protocol": "kmbox_net",
            "target_enabled": True,
            "target": {},
            "host": "",
            "port": 0,
            "uuid": "",
            "dry_run": False,
        },
        "original_pc": {
            "capture": "WGC",
            "input": "PostMessage",
            "recognition_width": 1280,
            "recognition_height": 720,
        },
        "game_language": "zh_CN",
    }
    path = tmp_path / "dualpc.json"
    path.write_text(json.dumps(raw), encoding="utf-8")

    loaded = Settings.load(path, native_host=True)
    assert loaded.kmbox.protocol == "sendinput"
    assert loaded.kmbox.target_enabled is False
    assert loaded.kmbox.target == {}
    assert loaded.kmbox.position_settle == 0.05
    assert loaded.kmbox.ui_click_hold == 0.06
    assert loaded.capture.crop is None
    assert loaded.capture.output_width == 1280
    assert loaded.capture.output_height == 720

    # DXGI remote mode with kmbox_net still validates the KMBox address.
    raw["capture"]["recognition_mode"] = "remote"
    path.write_text(json.dumps(raw), encoding="utf-8")
    with pytest.raises(ValueError, match="Address cannot be empty"):
        Settings.load(path, native_host=True)


@pytest.mark.parametrize('protocol,absolute', [('kmbox_net', False), ('sendinput', True)])
def test_workshop_controller_uses_the_host_input_capabilities(monkeypatch, protocol, absolute):
    import dualpc.capture
    import dualpc.controllers
    import dualpc.device
    import dualpc.interaction
    from dualpc.settings import BoxSettings
    from native_io import install_native_io
    # Restore the process-wide compatibility factories after checking the facade.
    for module, name in [(dualpc.capture, 'CaptureReader'), (dualpc.controllers, 'create_controller'),
                         (dualpc.device, 'CaptureReader'), (dualpc.interaction, 'create_controller')]:
        monkeypatch.setattr(module, name, getattr(module, name))
    calls = []

    class Channel:
        def request(self, op, **fields):
            calls.append((op, fields))
            return {'box': {'connected': True, 'keyboard': True, 'absolute': absolute}}

    _, controller_class = install_native_io(Channel())
    settings = BoxSettings(protocol=protocol, uuid='unfinished' if absolute else '')
    controller = controller_class(settings)
    controller.connect()
    assert controller.supports_absolute is absolute
    controller.absolute(400, 300, 1920, 1080)
    assert calls[-1] == ('absolute', {'x': 400, 'y': 300, 'width': 1920, 'height': 1080})
    controller.close(release=False)


@pytest.mark.parametrize("fmt,channels", [("RGB3", 3), ("RGB4", 4)])
def test_bottom_up_and_stride(fmt, channels):
    raw = np.zeros((2, 12), dtype=np.uint8)
    raw[0, :3] = [1, 2, 3]
    raw[1, :3] = [4, 5, 6]
    image = decode_frame(dict(width=2, height=2, stride=12, format=fmt, bottom_up=True), raw.tobytes())
    assert image.shape == (2, 2, 3)
    assert image[0, 0].tolist() == [4, 5, 6]


@pytest.mark.parametrize("fmt", ["NV12", "I420", "P010"])
def test_padded_planar_yuv(fmt):
    width, height, stride = 4, 4, 8
    raw = np.full((height * 3 // 2, stride), 128, np.uint8)
    raw[:height] = 16
    if fmt == "P010":
        raw = (raw.astype(np.uint16) << 8)
        stride *= 2
    image = decode_frame(dict(width=width, height=height, stride=stride, format=fmt), raw.tobytes())
    assert image.shape == (height, width, 3)
    assert not image.any()


def test_truncated_frame_rejected():
    with pytest.raises(ValueError, match="不完整"):
        decode_frame(dict(width=4, height=4, stride=4, format="NV12"), bytes(2))


def test_mjpeg():
    source = np.full((16, 24, 3), 100, np.uint8)
    success, encoded = cv2.imencode(".jpg", source)
    assert success
    result = decode_frame(dict(width=24, height=16, stride=24, format="MJPG"), encoded.tobytes())
    np.testing.assert_allclose(result, source, atol=1)
