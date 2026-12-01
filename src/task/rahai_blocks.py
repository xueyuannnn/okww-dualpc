"""Vision and move planning for the 8x8 score board."""

import time
from dataclasses import dataclass
from functools import lru_cache

import cv2
import numpy as np


WIDTH, HEIGHT = 2048, 1152
SIZE = 8
BOARD_X, BOARD_Y, CELL = 537.5, 89.4, 121.65
TRAY_X, TILE = 1785.5, 38.3
TRAY_LAYOUTS = ((495, 735), (375, 615, 855), (255, 495, 735, 975))
ROWS = tuple(255 << (SIZE * r) for r in range(SIZE))
COLS = tuple(0x0101010101010101 << c for c in range(SIZE))
FULL = (1 << (SIZE * SIZE)) - 1
CHOOSE_MOVE_BEAM_WIDTH = 96
CHOOSE_MOVE_TIME_BUDGET = 3.0


@dataclass(frozen=True)
class Piece:
    slot: int
    cells: tuple
    pickup: tuple


@dataclass(frozen=True)
class Move:
    slot: int
    turns: int
    row: int
    col: int
    cells: tuple
    mask: int

    @property
    def drop(self):
        width = max(x for x, _ in self.cells) + 1
        height = max(y for _, y in self.cells) + 1
        return (BOARD_X + (self.col + width / 2) * CELL,
                BOARD_Y + (self.row + height / 2) * CELL)


@dataclass(frozen=True)
class Board:
    mask: int
    pieces: tuple
    fixed: int = 0


def canonical_frame(frame):
    if frame is None or abs(frame.shape[1] / frame.shape[0] - 16 / 9) > 0.012:
        return None
    return cv2.resize(frame[:, :, :3], (WIDTH, HEIGHT), interpolation=cv2.INTER_AREA)


def _value(frame, x, y, radius=7):
    x, y = round(x), round(y)
    return float(np.median(frame[y-radius:y+radius+1, x-radius:x+radius+1].max(axis=2)))


def _board_masks(frame, preview_fixed=0):
    """Vote across each tile so the floating rotation hint is not a tile."""
    centers_x = BOARD_X + (np.arange(SIZE) + .5) * CELL
    centers_y = BOARD_Y + (np.arange(SIZE) + .5) * CELL
    votes = np.zeros((SIZE, SIZE), dtype=np.uint8)
    fixed_votes = np.zeros_like(votes)
    # Completed lines brighten gray tiles while the piece is still held.
    fixed_limit = 155
    if preview_fixed:
        fixed_cells = [(preview_fixed >> i) & 1 for i in range(SIZE * SIZE)]
        fixed_limit = np.where(np.reshape(fixed_cells, (SIZE, SIZE)), 180, fixed_limit)
    for dx, dy in ((-24, -25), (24, -25), (-24, 25), (24, 25)):
        x = np.rint(centers_x + dx).astype(int)
        y = np.rint(centers_y + dy).astype(int)
        colors = frame[y[:, None], x[None, :]]
        bright = colors.max(axis=2)
        chroma = bright - colors.min(axis=2)
        fixed = (bright >= 80) & (bright <= fixed_limit) & (chroma <= 15)
        # The blue gradient on empty cells can reach 170 near the top.
        blue_background = (colors[:, :, 0] == bright) & (bright < 190) & (
            colors[:, :, 1] < 60) & (colors[:, :, 2] < 65)
        votes += ((bright >= 155) & (chroma > 40) & ~blue_background) | fixed
        fixed_votes += fixed
    return tuple(sum(1 << int(i) for i in np.flatnonzero(v.ravel() >= 3)) for v in (votes, fixed_votes))


def _read_piece(frame, slot, cy):
    radius = 88
    x0, y0 = round(TRAY_X) - radius, cy - radius
    crop = frame[y0:cy + radius, x0:x0 + 2 * radius]
    maximum = crop.max(axis=2)
    # Discard the neutral cursor even when it touches a piece and would
    # otherwise expand its bounding box.
    bright = (maximum > 105) & (maximum - crop.min(axis=2) > 40)
    # Ignore disconnected counter glyphs and small compression artifacts.
    _, labels, stats, _ = cv2.connectedComponentsWithStats(bright.astype(np.uint8), connectivity=8)
    intact = stats[:, cv2.CC_STAT_AREA] >= 120
    intact[0] = False
    bright = intact[labels]
    ys, xs = np.where(bright)
    if len(xs) < 20:
        return None
    if len(xs) < 800:
        raise ValueError("Tray contains a partial tile")
    w, h = round((xs.max() - xs.min() + 1) / TILE), round((ys.max() - ys.min() + 1) / TILE)
    if not (1 <= w <= 5 and 1 <= h <= 5):
        raise ValueError("Tray piece dimensions are invalid")
    cx = x0 + (int(xs.max()) + int(xs.min())) / 2
    center_y = y0 + (int(ys.max()) + int(ys.min())) / 2
    if abs(cx - TRAY_X) > 5 or abs(center_y - cy) > 5:
        raise ValueError("Tray piece is not centered")
    points = {(x, y): (cx + (x - (w - 1) / 2) * TILE, center_y + (y - (h - 1) / 2) * TILE)
              for y in range(h) for x in range(w)}
    def tile_at_center(x, y):
        x, y = round(x) - x0, round(y) - y0
        # Use the same connected foreground as the bounds. The blue tray
        # background can be bright enough to fill the holes of an L shape.
        return np.count_nonzero(bright[y - 7:y + 8, x - 7:x + 8]) > 112

    cells = tuple(sorted(p for p, center in points.items() if tile_at_center(*center)))
    if not cells or max(x for x, _ in cells) != w - 1 or max(y for _, y in cells) != h - 1:
        raise ValueError("Tray piece was only partially recognized")
    reached = {cells[0]}
    while neighbors := {p for p in cells if p not in reached and
                         any(abs(p[0] - x) + abs(p[1] - y) == 1 for x, y in reached)}:
        reached.update(neighbors)
    if len(reached) != len(cells) or not 900 * len(cells) <= len(xs) <= 1580 * len(cells):
        raise ValueError("Tray pixels do not match an intact piece")
    pickup = min((points[p] for p in cells), key=lambda p: (p[0] - cx)**2 + (p[1] - center_y)**2)
    return Piece(slot, cells, pickup)


def read_board(frame):
    if frame is None:
        return None
    # Confirm the event icon and upper grid border.
    icon = frame[44:102, 50:110]
    if np.count_nonzero(icon.min(axis=2) > 181) < 210:
        return None
    if not any(_value(frame, 1024, y, 3) - _value(frame, 1024, y + 8, 2) > 45
               for y in range(66, 92)):
        return None
    # Check both the dark tray interiors and the bright gaps between them.
    # The blue theme reaches 88 at the upper ends of the tray interiors.
    # The interior samples alone can accidentally land in neighboring trays.
    layouts = [layout for layout in TRAY_LAYOUTS if
               all(_value(frame, 1710, cy + dy, 3) < 95 for cy in layout for dy in (-82, 82))
               and all(_value(frame, 1710, (a + b) // 2, 3) > 105 for a, b in zip(layout, layout[1:]))]
    layouts = [layout for layout in layouts if not any(set(layout) < set(other) for other in layouts)]
    trays = []
    for layout in layouts:
        try:
            pieces = tuple(piece for slot, cy in enumerate(layout)
                           if (piece := _read_piece(frame, slot, cy)) is not None)
        except ValueError:
            # A bright piece in a three-tray board can look like a divider
            # in the two-tray layout. Reject layouts with off-center pieces.
            continue
        trays.append(pieces)
    if len(trays) != 1:
        return None
    mask, fixed = _board_masks(frame)
    return Board(mask, trays[0], fixed)


def clear_lines(mask, fixed=0):
    """Gray blocks contribute to full lines but stay in place when cleared."""
    lines = [line for line in (*ROWS, *COLS) if mask & line == line]
    for line in lines:
        mask &= ~line
    return mask | fixed, len(lines)


@lru_cache(maxsize=128)
def placements(cells):
    result, seen = [], set()
    for turns in range(4):
        if cells not in seen:
            seen.add(cells)
            w = max(x for x, _ in cells) + 1
            h = max(y for _, y in cells) + 1
            for r in range(SIZE - h + 1):
                for c in range(SIZE - w + 1):
                    mask = sum(1 << ((r + y) * SIZE + c + x) for x, y in cells)
                    result.append((turns, r, c, cells, mask))
        bottom = max(y for _, y in cells)
        cells = tuple(sorted((bottom - y, x) for x, y in cells))
    return tuple(result)


@lru_cache(maxsize=65536)
def board_value(mask):
    empty = FULL ^ mask
    left, right = COLS[0], COLS[-1]
    horizontal = empty & (empty >> 1) & ~right
    squares = (horizontal & (horizontal >> SIZE)).bit_count()
    isolated = empty & ~((empty << SIZE) | (empty >> SIZE) |
                         ((empty & ~right) << 1) | ((empty & ~left) >> 1))
    near = sum(max(0, (mask & line).bit_count() - 4)**2 for line in (*ROWS, *COLS))
    return 2 * squares + near - 12 * isolated.bit_count() - 2 * mask.bit_count()


def choose_move(board, excluded=()):
    """Search the batch, retaining the best legal move from the last completed depth."""
    deadline = time.monotonic() + CHOOSE_MOVE_TIME_BUDGET
    batch = {p.slot: placements(p.cells) for p in board.pieces}
    states = [(board.mask, tuple(batch), 0, 0, None)]
    best = None
    for depth in range(len(batch)):
        candidates = {}
        for mask, remaining, score, first_lines, first in states:
            # Always evaluate the first ply so a timeout can still return a legal move.
            if depth and time.monotonic() >= deadline:
                return best
            for slot in remaining:
                rest = tuple(s for s in remaining if s != slot)
                for p in batch[slot]:
                    tile_mask = p[-1]
                    if tile_mask & mask or (first is None and (slot, tile_mask) in excluded):
                        continue
                    after, lines = clear_lines(mask | tile_mask, board.fixed)
                    total = score + lines * (lines + 1) * 30
                    move = first or Move(slot, *p)
                    initial = first_lines if first else lines
                    rank = (total + board_value(after), initial, -move.turns)
                    key = (after, rest)
                    if key not in candidates or rank > candidates[key][0]:
                        candidates[key] = (rank, (after, rest, total, initial, move))
        if not candidates:
            break
        if depth == len(batch) - 1:
            return max(candidates.values(), key=lambda candidate: candidate[0])[1][-1]
        ordered = sorted(candidates.values(), key=lambda candidate: candidate[0], reverse=True)
        best = ordered[0][1][-1]
        # Preserve alternatives for each remaining subset within the total beam.
        counts = {}
        states = []
        for _, state in ordered:
            rest = state[1]
            if counts.get(rest, 0) < 24:
                states.append(state)
                counts[rest] = counts.get(rest, 0) + 1
                if len(states) == CHOOSE_MOVE_BEAM_WIDTH:
                    break
    return best


def preview_matches(frame, board, move):
    # A matching footprint requires one new occupied cell per tile in the move.
    return frame is not None and _board_masks(frame, board.fixed) == (board.mask | move.mask, board.fixed)


def drag_correction(frame, reference, move):
    """Find the cursor correction from the moving tiles, excluding the unchanged board."""
    if frame is None or reference is None:
        return None
    left, top = round(BOARD_X - CELL), max(0, round(BOARD_Y - CELL))
    right = round(BOARD_X + (SIZE + 1) * CELL)
    bottom = min(HEIGHT, round(BOARD_Y + (SIZE + 1) * CELL))
    region = np.s_[top:bottom, left:right]
    crop = frame[region]
    bright = crop.max(axis=2)
    changed = cv2.absdiff(crop, reference[region]).max(axis=2) > 32
    tiles = changed & (bright >= 155) & (bright - crop.min(axis=2) > 40)
    _, _, stats, centers = cv2.connectedComponentsWithStats(tiles.astype(np.uint8), connectivity=4)
    centers = [(x + left, y + top) for (_, _, width, height, area), (x, y) in zip(stats[1:], centers[1:])
               if .82 * CELL <= width <= 1.04 * CELL and .82 * CELL <= height <= 1.04 * CELL
               and area >= .66 * CELL**2]
    if len(centers) != len(move.cells):
        return None
    min_x, min_y = (min(axis) for axis in zip(*centers))
    positions = [(round((x - min_x) / CELL), round((y - min_y) / CELL)) for x, y in centers]
    if sorted(positions) != sorted(move.cells):
        return None
    offsets = [(BOARD_X + (move.col + cell_x + .5) * CELL - x,
                BOARD_Y + (move.row + cell_y + .5) * CELL - y)
               for (x, y), (cell_x, cell_y) in zip(centers, positions)]
    dx, dy = (float(np.median(axis)) for axis in zip(*offsets))
    if max(abs(dx), abs(dy)) > CELL or any(abs(x - dx) > 12 or abs(y - dy) > 12 for x, y in offsets):
        return None
    return dx, dy


def score_bar_full(frame):
    """The far end stays magenta even under the darkened rewards overlay."""
    if frame is None:
        return False
    pixels = frame[194:215, 459:470].astype(np.int16)
    return bool(np.median(pixels[:, :, 2] - pixels[:, :, 1]) >= 6 and
                np.median(pixels[:, :, 0] - pixels[:, :, 1]) >= 6)
