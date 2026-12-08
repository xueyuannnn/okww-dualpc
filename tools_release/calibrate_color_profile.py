"""Derive a colour-range override for any capture device / character from one frame.

Usage:
  python tools_release/calibrate_color_profile.py \
      --image combat.png --profile native/resources/color-profiles.json \
      --mode rgb24_card --range 168,71,234,179,82,245 \
      --roi 1583,927,80,80 --ring 0.395,0.496 [--write]

`--range` is the standard BGR lower/upper pair (six integers), `--roi` is the
region on a 1920x1080 frame, `--ring` optionally keeps only an annulus.
Without `--write` the suggested override is printed only.
"""

import argparse
import json
from pathlib import Path

import cv2
import numpy as np


def standard_hue(lower, upper):
    center = np.uint8([[[(lower[0] + upper[0]) / 2, (lower[1] + upper[1]) / 2,
                        (lower[2] + upper[2]) / 2]]])
    return float(cv2.cvtColor(center, cv2.COLOR_BGR2HSV)[0, 0, 0])


def dominant_cluster(image, ring, reference_hue):
    if ring is not None:
        r1, r2 = ring
        h, w = image.shape[:2]
        mask = np.zeros((h, w), np.uint8)
        cv2.circle(mask, (w // 2, h // 2), int(r2 * h), 255, -1)
        cv2.circle(mask, (w // 2, h // 2), int(r1 * h), 0, -1)
        pixels = image[mask > 0]
    else:
        pixels = image.reshape(-1, 3)
    pixels = pixels[np.any(pixels != 0, axis=1)]
    if len(pixels) < 16:
        raise SystemExit('ROI 内有效像素不足，无法标定')
    sample = pixels.astype(np.float32)
    clusters = min(4, len(sample))
    _, labels, centers = cv2.kmeans(sample, clusters, None,
                                    (cv2.TERM_CRITERIA_EPS + cv2.TERM_CRITERIA_MAX_ITER, 40, 0.5),
                                    8, cv2.KMEANS_PP_CENTERS)
    hues = [float(cv2.cvtColor(np.uint8([[c]]), cv2.COLOR_BGR2HSV)[0, 0, 0]) for c in centers]
    distance = [min(abs(h - reference_hue), 180 - abs(h - reference_hue)) for h in hues]
    # Prefer the largest cluster whose hue is close to the standard colour.
    sizes = [int((labels == i).sum()) for i in range(clusters)]
    candidates = [i for i, d in enumerate(distance) if d <= 18]
    chosen = max(candidates or [int(np.argmin(distance))], key=lambda i: sizes[i])
    close = sample[labels.ravel() == chosen]
    low = np.percentile(close, 5, axis=0)
    high = np.percentile(close, 95, axis=0)
    # Small symmetric tolerance keeps neighbouring icons out of the range.
    margin = np.array([8., 8., 8.])
    return np.clip(low - margin, 0, 255).round().astype(int), np.clip(high + margin, 0, 255).round().astype(int)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--image', required=True)
    parser.add_argument('--profile', required=True)
    parser.add_argument('--mode', required=True)
    parser.add_argument('--range', required=True, help='BGR lo0,lo1,lo2,hi0,hi1,hi2')
    parser.add_argument('--roi', required=True, help='x,y,w,h')
    parser.add_argument('--ring', help='inner,outer ratios, e.g. 0.395,0.496')
    parser.add_argument('--write', action='store_true')
    args = parser.parse_args()

    standard = [int(v) for v in args.range.split(',')]
    assert len(standard) == 6
    x, y, w, h = (int(v) for v in args.roi.split(','))
    frame = cv2.imread(args.image)
    if frame is None:
        raise SystemExit('无法读取图像')
    roi = frame[y:y + h, x:x + w]
    ring = tuple(float(v) for v in args.ring.split(',')) if args.ring else None
    low, high = dominant_cluster(roi, ring, standard_hue(standard[:3], standard[3:]))
    override = [*low.tolist(), *high.tolist()]
    result = {'key': ','.join(str(v) for v in standard), 'override': override}
    print(json.dumps(result, ensure_ascii=False))
    if args.write:
        path = Path(args.profile)
        config = json.loads(path.read_text('utf-8'))
        config.setdefault('profiles', {}).setdefault(args.mode, {}).setdefault('overrides', {})[result['key']] = override
        config['profiles'][args.mode]['enabled'] = True
        path.write_text(json.dumps(config, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        print('written to', path)


if __name__ == '__main__':
    main()
