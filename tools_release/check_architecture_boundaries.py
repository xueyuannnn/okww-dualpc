"""Release gate for the three-language responsibility boundary.

Rust  : flow, state, decisions, rotation sequencing. May pass recognition
        parameters through the typed bridge, never process pixels.
C++   : capture, image processing, hardware input, UI, low-level bridge.
Python: workshop/team scripts and user logic, through the bridge only.

Run before every build/release:
  .venv/Scripts/python.exe tools_release/check_architecture_boundaries.py
  .venv/Scripts/python.exe tools_release/check_architecture_boundaries.py --self-test
"""

import argparse
import json
import re
import sys
import tempfile
from pathlib import Path

RUST_IMAGE_PRIMITIVES = re.compile(
    r'\bcv::|\bcv2\.|\bopencv\b|COLOR_BGR2HSV|COLOR_HSV2BGR|'
    r'\binRange\s*\(|\bcvtColor\s*\(|\bcountNonZero\s*\(|\bmeanStdDev\s*\(|'
    r'\bcv::Mat\b|\bbitwise_and\s*\(', re.IGNORECASE)
RUST_FORBIDDEN_DEPS = re.compile(
    r'^\s*(opencv|image|ndarray|pynput|rdev|winit|egui|qt|iced)\s*=', re.IGNORECASE | re.MULTILINE)
RUST_SECOND_CALIBRATION = re.compile(r'\brgb24\b|\bColorRule\b|\badaptColorRange\b')
PYTHON_DIRECT_HARDWARE = re.compile(
    r'^\s*(?:import|from)\s+(pynput|pyautogui|pydirectinput|keyboard|mouse|mss|dxcam|PySide\d*|PyQt\d*)\b|'
    r'\bctypes\.windll\b|\bcv2\.VideoCapture\s*\(', re.IGNORECASE | re.MULTILINE)
LEGACY_WIN32 = re.compile(r'^\s*(?:import|from)\s+(win32api|win32con|win32gui|win32process)\b', re.MULTILINE)

# Frozen legacy exceptions: original single-PC Python tasks predate the
# three-layer split. New files must never be added to this set.
LEGACY_WIN32_ALLOWED = {
    'src/task/MouseResetTask.py',
    'src/task/MultiAccountDailyTask.py',
}

REQUIRED_CPP_ANCHORS = {
    'native/host/runtime/character.hpp': ['virtual int segmentedGauge(', 'virtual double whiteRatio('],
    'native/host/runtime/combat_session.hpp': ['class CombatSession final : public CombatHost'],
    'native/host/runtime/character_bridge.cpp': ['host_.segmentedGauge(', 'host_.imageRegion('],
    'native/host/runtime/combat_vision.cpp': ['segmentedGaugeValue(', 'cv::inRange('],
}


def _text(path):
    return path.read_text('utf-8', errors='replace')


def _non_comment_lines(text):
    return '\n'.join(line for line in text.splitlines()
                     if not line.lstrip().startswith(('//', '/*', '*', '#')))


def check(root):
    violations = []
    rust_files = sorted((root / 'crates').rglob('*.rs'))
    for path in rust_files:
        rel = path.relative_to(root).as_posix()
        code = _non_comment_lines(_text(path))
        for match in RUST_IMAGE_PRIMITIVES.finditer(code):
            line = code[:match.start()].count('\n') + 1
            violations.append(('R1', rel, line, 'Rust must not implement image primitives: ' + match.group(0)))
        if '/rotation/' in rel:
            for match in RUST_SECOND_CALIBRATION.finditer(code):
                line = code[:match.start()].count('\n') + 1
                violations.append(('R3', rel, line,
                                   'Rust rotations must not own a second colour calibration: ' + match.group(0)))
    for path in sorted((root / 'crates').rglob('Cargo.toml')):
        rel = path.relative_to(root).as_posix()
        for match in RUST_FORBIDDEN_DEPS.finditer(_text(path)):
            violations.append(('R2', rel, 0, 'Rust must not depend on an image/input/UI crate: ' + match.group(0).strip()))

    # Python workshop/character scripts reach the host only through the bridge.
    py_roots = [root / 'workshop', root / 'src/char']
    py_files = sorted(p for base in py_roots if base.exists() for p in base.rglob('*.py'))
    for path in py_files:
        rel = path.relative_to(root).as_posix()
        for match in PYTHON_DIRECT_HARDWARE.finditer(_text(path)):
            violations.append(('R5', rel, 0, 'Workshop Python must not use hardware/capture APIs directly: '
                               + match.group(0).strip()))

    # Freeze the known legacy single-PC exceptions; any new win32 user fails.
    legacy = set()
    task_dir = root / 'src/task'
    if task_dir.exists():
        for path in sorted(task_dir.rglob('*.py')):
            rel = path.relative_to(root).as_posix()
            if LEGACY_WIN32.search(_text(path)):
                legacy.add(rel)
    for rel in sorted(legacy - LEGACY_WIN32_ALLOWED):
        violations.append(('R6', rel, 0, 'New Python file uses Win32 hardware/window APIs; '
                                         'route through the C++ bridge instead'))

    for rel, anchors in REQUIRED_CPP_ANCHORS.items():
        path = root / rel
        if not path.is_file():
            violations.append(('R4', rel, 0, 'Required C++ central entry is missing'))
            continue
        content = _text(path)
        for anchor in anchors:
            if anchor not in content:
                violations.append(('R4', rel, 0, 'C++ central entry no longer provides: ' + anchor))
    return violations, dict(rust_files=len(rust_files), python_files=len(py_files),
                            legacy_exceptions=sorted(legacy))


def self_test():
    cases = []
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for rel, anchors in REQUIRED_CPP_ANCHORS.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            if rel.endswith('.json'):
                path.write_text('{"auto":{},"profiles":{}}\n', encoding='utf-8')
            else:
                path.write_text('\n'.join(anchors) + '\n', encoding='utf-8')
        (root / 'crates/okww-core/src/rotation').mkdir(parents=True, exist_ok=True)
        (root / 'crates/okww-core').joinpath('Cargo.toml').write_text('[package]\nname="x"\n', encoding='utf-8')
        clean = root / 'crates/okww-core/src/rotation/clean.rs'
        clean.write_text('fn decide() -> f64 { self.observe(15, "", "", &[168., 71., 234.]) }\n', encoding='utf-8')
        (root / 'workshop').mkdir(exist_ok=True)
        (root / 'workshop/bridge.py').write_text('from ok.util.color import color_range_to_bound\n', encoding='utf-8')
        (root / 'src/char').mkdir(parents=True, exist_ok=True)
        (root / 'src/task').mkdir(parents=True, exist_ok=True)
        for rel in LEGACY_WIN32_ALLOWED:
            (root / rel).write_text('import win32api\n', encoding='utf-8')

        clean_violations, _ = check(root)
        cases.append(('clean tree passes', not clean_violations))

        clean.write_text('fn bad() { cv::inRange(image, lower, upper, mask); }\n', encoding='utf-8')
        v, _ = check(root)
        cases.append(('R1 catches Rust image primitive', any(x[0] == 'R1' for x in v)))

        clean.write_text('fn decide() { self.flag(6.) }\nlet rgb24 = true;\n', encoding='utf-8')
        v, _ = check(root)
        cases.append(('R3 catches second Rust calibration', any(x[0] == 'R3' for x in v)))

        clean.write_text('fn decide() {}\n', encoding='utf-8')
        (root / 'crates/okww-core/Cargo.toml').write_text('[dependencies]\nopencv = "4"\n', encoding='utf-8')
        v, _ = check(root)
        cases.append(('R2 catches image dependency', any(x[0] == 'R2' for x in v)))

        (root / 'crates/okww-core/Cargo.toml').write_text('[package]\nname="x"\n', encoding='utf-8')
        (root / 'workshop/bridge.py').write_text('import pynput\n', encoding='utf-8')
        v, _ = check(root)
        cases.append(('R5 catches direct Python hardware', any(x[0] == 'R5' for x in v)))

        (root / 'workshop/bridge.py').write_text('from ok.util.color import color_range_to_bound\n', encoding='utf-8')
        (root / 'src/task/NewTask.py').write_text('import win32gui\n', encoding='utf-8')
        v, _ = check(root)
        cases.append(('R6 freezes legacy exceptions', any(x[0] == 'R6' for x in v)))

        (root / 'src/task/NewTask.py').unlink()
        (root / next(iter(REQUIRED_CPP_ANCHORS))).unlink()
        v, _ = check(root)
        cases.append(('R4 catches missing C++ entry', any(x[0] == 'R4' for x in v)))

    # The real repository must also pass.
    real_root = Path(__file__).resolve().parents[1]
    real_violations, summary = check(real_root)
    cases.append(('current repository passes', not real_violations))
    return cases, real_violations, summary


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', default=str(Path(__file__).resolve().parents[1]))
    parser.add_argument('--self-test', action='store_true')
    parser.add_argument('--json', action='store_true')
    args = parser.parse_args()
    if args.self_test:
        cases, violations, summary = self_test()
        for name, ok in cases:
            print(('PASS  ' if ok else 'FAIL  ') + name)
        if any(not ok for _, ok in cases):
            print(json.dumps({'self_test': 'failed', 'violations': violations}, ensure_ascii=False, indent=2))
            return 1
        print(json.dumps({'self_test': 'ok', 'repository': summary}, ensure_ascii=False, indent=2))
        return 0
    violations, summary = check(Path(args.root))
    if args.json:
        print(json.dumps({'ok': not violations, 'summary': summary,
                          'violations': [dict(rule=r, file=f, line=l, detail=d)
                                         for r, f, l, d in violations]}, ensure_ascii=False, indent=2))
    else:
        print('Architecture boundary check: ' + ('PASS' if not violations else 'FAIL'))
        print(json.dumps(summary, ensure_ascii=False))
        for rule, file, line, detail in violations:
            print(f'  [{rule}] {file}:{line} {detail}')
    return 1 if violations else 0


if __name__ == '__main__':
    sys.exit(main())
