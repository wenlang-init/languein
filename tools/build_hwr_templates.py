#!/usr/bin/env python3
"""Build embedded handwriting templates from hanzi-writer-data medians.

The generated file src/hwr_templates.inc is derived from hanzi-writer-data
2.0.1 (Arphic Public License). The script only keeps the 3500 characters of
data/char_whitelist_l1.txt, normalizes each character's median strokes to a
unit box, flips the y axis to image coordinates (y grows downward), resamples
every stroke to 16 points by arc length and quantizes the coordinates to uint8. See LICENSES/ARPHICPL.TXT and THIRD_PARTY_NOTICES.md.

Usage:
  python tools/build_hwr_templates.py --data path/to/hanzi-writer-data-dir
  python tools/build_hwr_templates.py --download
  python tools/build_hwr_templates.py --data path --check
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import sys
import tarfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA_DIR = ROOT / 'data'
WHITELIST_PATH = DATA_DIR / 'char_whitelist_l1.txt'
OUT_PATH = ROOT / 'src' / 'hwr_templates.inc'
SOURCE_URL = 'https://registry.npmjs.org/hanzi-writer-data/-/hanzi-writer-data-2.0.1.tgz'
TARBALL_SHA256 = '72baf3d82b114e60d6e40ea05f24d2262a05cd39d544e2f322ba2fceb7beff15'
MEMBER_PREFIX = 'package/'
RESAMPLE_POINTS = 16
MAX_STROKES = 24


def load_whitelist() -> list[str]:
    chars = [line.strip() for line in WHITELIST_PATH.read_text(encoding='utf-8').splitlines() if line.strip()]
    if len(chars) != 3500 or len(set(chars)) != 3500:
        raise SystemExit(f'{WHITELIST_PATH}: expected 3500 unique characters')
    return chars


def resample(points: list[tuple[float, float]], n: int = RESAMPLE_POINTS) -> list[tuple[float, float]]:
    if len(points) == 1:
        return [points[0]] * n
    lengths = [0.0]
    for i in range(1, len(points)):
        dx = points[i][0] - points[i - 1][0]
        dy = points[i][1] - points[i - 1][1]
        lengths.append(lengths[-1] + math.hypot(dx, dy))
    total = lengths[-1]
    if total <= 1e-9:
        return [points[0]] * n
    result: list[tuple[float, float]] = []
    seg = 0
    for j in range(n):
        target = total * j / (n - 1)
        while seg + 1 < len(lengths) - 1 and lengths[seg + 1] < target:
            seg += 1
        span = lengths[seg + 1] - lengths[seg]
        t = 0.0 if span <= 1e-12 else (target - lengths[seg]) / span
        t = min(1.0, max(0.0, t))
        x = points[seg][0] + (points[seg + 1][0] - points[seg][0]) * t
        y = points[seg][1] + (points[seg + 1][1] - points[seg][1]) * t
        result.append((x, y))
    return result


def quantize(value: float) -> int:
    q = int(round(value * 255.0))
    return 0 if q < 0 else (255 if q > 255 else q)


def encode_character(medians: list[list[list[float]]]) -> list[list[tuple[int, int]]]:
    if not medians or len(medians) > MAX_STROKES:
        raise ValueError(f'unsupported stroke count {len(medians)}')
    all_points = [(float(p[0]), float(p[1])) for stroke in medians for p in stroke]
    if not all_points:
        raise ValueError('empty medians')
    min_x = min(p[0] for p in all_points)
    max_x = max(p[0] for p in all_points)
    min_y = min(p[1] for p in all_points)
    max_y = max(p[1] for p in all_points)
    span = max(max_x - min_x, max_y - min_y)
    if span <= 1e-9:
        span = 1.0
    center_x = (min_x + max_x) / 2.0
    center_y = (min_y + max_y) / 2.0
    encoded: list[list[tuple[int, int]]] = []
    for stroke in medians:
        if not stroke:
            raise ValueError('empty stroke')
        # hanzi-writer medians use a y-up coordinate system; flip to image coordinates (y down)
        # so rendered templates are upright for the gesture renderer and the PP-OCRv6 backend.
        normalized = [((float(p[0]) - center_x) / span + 0.5, (center_y - float(p[1])) / span + 0.5) for p in stroke]
        sampled = resample(normalized)
        encoded.append([(quantize(x), quantize(y)) for x, y in sampled])
    return encoded


def load_characters(data_dir: Path, whitelist: list[str]) -> dict[str, list[list[tuple[int, int]]]]:
    characters: dict[str, list[list[tuple[int, int]]]] = {}
    missing: list[str] = []
    for ch in whitelist:
        path = data_dir / f'{ch}.json'
        if not path.exists():
            missing.append(ch)
            continue
        obj = json.loads(path.read_text(encoding='utf-8'))
        medians = obj.get('medians')
        if not isinstance(medians, list) or not medians:
            missing.append(ch)
            continue
        characters[ch] = encode_character(medians)
    if missing:
        raise SystemExit(f'{len(missing)} characters missing or without medians in {data_dir}: {"".join(missing[:30])}')
    return characters


def render(characters: dict[str, list[list[tuple[int, int]]]]) -> str:
    ordered = sorted(characters.items(), key=lambda item: (len(item[1]), ord(item[0])))
    point_bytes = bytearray()
    records: list[tuple[str, int, int]] = []
    for ch, strokes in ordered:
        offset = len(point_bytes)
        for stroke in strokes:
            for x, y in stroke:
                point_bytes.append(x)
                point_bytes.append(y)
        records.append((ch, offset, len(strokes)))
    total_strokes = sum(stroke_count for _, _, stroke_count in records)
    lines = [
        '/* Auto-generated by tools/build_hwr_templates.py — do not edit by hand.',
         ' *',
        ' * Modified data notice (Arphic Public License, Section 2a):',
         ' *   Source : hanzi-writer-data 2.0.1 medians (derived from Make Me a Hanzi /',
         ' *            Arphic PL fonts), downloaded 2026-12-25.',
         ' *   Changes: kept the 3500 characters of the level-1 whitelist; normalized each',
         ' *            glyph to a unit box preserving aspect ratio; flipped the y axis from',
         ' *            the source\'s y-up convention to image coordinates (y grows downward);',
         ' *            resampled every stroke to 16 points by arc length; quantized',
         ' *            coordinates to uint8.',
         ' *   License: Arphic Public License; see LICENSES/ARPHICPL.TXT. NO WARRANTY.',
         ' */',
        f'/* records={len(records)} strokes={total_strokes} bytes={len(point_bytes)} */',
        'static const unsigned char HWR_TEMPLATE_POINTS[] = {',
    ]
    for i in range(0, len(point_bytes), 24):
        chunk = point_bytes[i:i + 24]
        lines.append('    ' + ', '.join(f'0x{b:02X}' for b in chunk) + ',')
    lines.append('};')
    lines.append('static const HwrTemplateRecord HWR_TEMPLATES[] = {')
    for ch, offset, stroke_count in records:
        escaped = ''.join(f'\\x{b:02X}' for b in ch.encode('utf-8'))
        lines.append(f'    {{ "{escaped}", {offset}u, {stroke_count}u }},')
    lines.append('};')
    lines.append(f'#define HWR_TEMPLATE_COUNT {len(records)}u')
    lines.append('')
    return '\n'.join(lines)


def download_package(cache_path: Path) -> Path:
    if cache_path.exists() and hashlib.sha256(cache_path.read_bytes()).hexdigest() == TARBALL_SHA256:
        return cache_path
    cache_path.parent.mkdir(parents=True, exist_ok=True)
    print(f'downloading {SOURCE_URL}')
    with urllib.request.urlopen(SOURCE_URL, timeout=120) as response:
        payload = response.read()
    digest = hashlib.sha256(payload).hexdigest()
    if digest != TARBALL_SHA256:
        raise SystemExit(f'tarball sha256 mismatch: {digest}')
    cache_path.write_bytes(payload)
    return cache_path


def extract_package(tarball: Path, whitelist: list[str]) -> Path:
    target = tarball.parent / 'hanzi-writer-data-2.0.1'
    target.mkdir(parents=True, exist_ok=True)
    needed = {f'{MEMBER_PREFIX}{ch}.json' for ch in whitelist}
    needed.add(f'{MEMBER_PREFIX}ARPHICPL.TXT')
    with tarfile.open(tarball, 'r:gz') as tf:
        for member in tf.getmembers():
            if member.name in needed and member.isfile():
                handle = tf.extractfile(member)
                if handle is None:
                    continue
                (target / Path(member.name).name).write_bytes(handle.read())
    return target


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--data', type=Path, help='directory containing <char>.json files from hanzi-writer-data')
    parser.add_argument('--download', action='store_true', help='download pinned hanzi-writer-data 2.0.1 into data/cache')
    parser.add_argument('--check', action='store_true', help='verify src/hwr_templates.inc is up to date')
    args = parser.parse_args()
    whitelist = load_whitelist()
    if args.download:
        tarball = download_package(DATA_DIR / 'cache' / 'hanzi-writer-data-2.0.1.tgz')
        data_dir = extract_package(tarball, whitelist)
    elif args.data:
        data_dir = args.data
    else:
        parser.error('provide --data DIR or --download')
    characters = load_characters(data_dir, whitelist)
    text = render(characters)
    if args.check:
        ok = OUT_PATH.exists() and OUT_PATH.read_text(encoding='utf-8') == text
        print('generated files are up to date' if ok else 'generated files differ; rebuild required')
        return 0 if ok else 1
    OUT_PATH.write_text(text, encoding='utf-8', newline='\n')
    total_strokes = sum(len(strokes) for strokes in characters.values())
    print(f'wrote {OUT_PATH.relative_to(ROOT)}: {len(characters)} characters, {total_strokes} strokes, {len(text.encode("utf-8"))} bytes')
    return 0


if __name__ == '__main__':
    sys.exit(main())
