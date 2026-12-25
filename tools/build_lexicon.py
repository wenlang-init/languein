#!/usr/bin/env python3
"""Build the pinyin9 lexicon from @pinyin-pro/data complete.json + curated.tsv.

Usage:
  python tools/build_lexicon.py --source path/to/complete.json
  python tools/build_lexicon.py --download
  python tools/build_lexicon.py --source path/to/complete.json --check
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import re
import sys
import tarfile
import unicodedata
import urllib.request
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA_DIR = ROOT / 'data'
EMBED_PATH = ROOT / 'src' / 'lexicon_embed.inc'
LEXICON_PATH = DATA_DIR / 'lexicon.tsv'
CURATED_PATH = DATA_DIR / 'curated.tsv'
WHITELIST_PATH = DATA_DIR / 'char_whitelist_l1.txt'
SOURCE_URL = 'https://registry.npmjs.org/@pinyin-pro/data/-/data-1.3.1.tgz'
TARBALL_SHA256 = 'f9c8d16bcb6882fb94ae60d65068b154d952533a43948e62c4ac0ae0e6bbd36a'
MEMBER_NAME = 'package/json/complete.json'

# Per-length caps keep the news-heavy source balanced: common single characters
# for free composition, common words/phrases for high-quality whole-token matches.
LENGTH_CAPS = {1: 3500, 2: 14000, 3: 2500, 4: 1200, 5: 200, 6: 100, 7: 60, 8: 40}
MAX_DIGITS = 48

# Tone-marked vowels, including umlaut forms. 'ü' is represented as 'v'.
UMLAUT = {'ü': 'v', 'ǖ': 'v', 'ǘ': 'v', 'ǚ': 'v', 'ǜ': 'v'}


def normalize_pinyin(raw: str) -> str | None:
    s = raw.strip().lower().replace('u:', 'v')
    s = ''.join(UMLAUT.get(ch, ch) for ch in s)
    s = unicodedata.normalize('NFD', s)
    s = ''.join(ch for ch in s if not unicodedata.combining(ch))
    s = re.sub(r'\s+', ' ', s)
    if not re.fullmatch(r'[a-z]+(?: [a-z]+)*', s):
        return None
    return s


def is_han(text: str) -> bool:
    return bool(text) and all('\u3400' <= ch <= '\u9fff' for ch in text)


def load_whitelist() -> set[str]:
    chars = {line.strip() for line in WHITELIST_PATH.read_text(encoding='utf-8').splitlines() if line.strip()}
    if len(chars) != 3500:
        raise SystemExit(f'{WHITELIST_PATH}: expected 3500 unique chars, got {len(chars)}')
    return chars


def load_curated() -> dict[tuple[str, str], float]:
    result: dict[tuple[str, str], float] = {}
    for lineno, raw in enumerate(CURATED_PATH.read_text(encoding='utf-8').splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith('#'):
            continue
        cols = line.split('\t')
        if len(cols) != 3:
            raise SystemExit(f'{CURATED_PATH}:{lineno}: expected 3 TSV columns')
        text, pinyin, weight_text = cols
        pinyin = normalize_pinyin(pinyin)
        if not is_han(text) or pinyin is None:
            raise SystemExit(f'{CURATED_PATH}:{lineno}: invalid text/pinyin')
        weight = float(weight_text)
        if weight <= 0:
            raise SystemExit(f'{CURATED_PATH}:{lineno}: weight must be positive')
        key = (text, pinyin)
        result[key] = max(result.get(key, 0.0), weight)
    return result


def load_source(source: Path, whitelist: set[str]) -> dict[tuple[str, str], float]:
    obj = json.loads(source.read_text(encoding='utf-8'))
    if not isinstance(obj, dict):
        raise SystemExit('unexpected complete.json root type')
    groups: dict[int, list[tuple[float, str, str]]] = defaultdict(list)
    skipped_invalid = 0
    skipped_rare = 0
    for text, value in obj.items():
        if not is_han(text):
            continue
        n = len(text)
        if n not in LENGTH_CAPS or not isinstance(value, list) or len(value) != 2:
            continue
        # The upstream complete.json contains a small amount of GBK/UTF-8
        # mojibake (e.g. 銆, 涓, 锛 with implausibly high weights). Keep only
        # words whose characters all belong to the 3500-char standard level-1 list.
        if not all(ch in whitelist for ch in text):
            skipped_rare += 1
            continue
        raw_pinyin, weight = value
        pinyin = normalize_pinyin(str(raw_pinyin))
        try:
            weight = float(weight)
        except (TypeError, ValueError):
            continue
        if pinyin is None or weight <= 0 or sum(len(s) for s in pinyin.split()) > MAX_DIGITS:
            skipped_invalid += 1
            continue
        groups[n].append((weight, text, pinyin))
    selected: dict[tuple[str, str], float] = {}
    for n, cap in LENGTH_CAPS.items():
        items = sorted(groups[n], key=lambda item: (-item[0], item[1], item[2]))[:cap]
        for weight, text, pinyin in items:
            selected[(text, pinyin)] = weight
    print(f'source entries: {len(obj)}; selected: {len(selected)}; skipped invalid: {skipped_invalid}; skipped outside level-1: {skipped_rare}')
    return selected


def download_source(cache_path: Path) -> Path:
    if cache_path.exists() and hashlib.sha256(cache_path.read_bytes()).hexdigest() == TARBALL_SHA256:
        return cache_path
    cache_path.parent.mkdir(parents=True, exist_ok=True)
    print(f'downloading {SOURCE_URL}')
    with urllib.request.urlopen(SOURCE_URL, timeout=60) as response:
        payload = response.read()
    digest = hashlib.sha256(payload).hexdigest()
    if digest != TARBALL_SHA256:
        raise SystemExit(f'tarball sha256 mismatch: {digest}')
    cache_path.write_bytes(payload)
    return cache_path


def extract_source(tarball: Path) -> Path:
    with tarfile.open(tarball, 'r:gz') as tf:
        member = tf.getmember(MEMBER_NAME)
        handle = tf.extractfile(member)
        if handle is None:
            raise SystemExit('complete.json missing from tarball')
        payload = handle.read()
    target = tarball.parent / 'complete.json'
    target.write_bytes(payload)
    print(f'extracted {target} ({len(payload)} bytes)')
    return target


def format_float(weight: float) -> str:
    return format(weight, '.6g')


def render(entries: list[tuple[str, str, float]]) -> tuple[str, str]:
    tsv_lines = [f'{text}\t{pinyin}\t{format_float(weight)}' for text, pinyin, weight in entries]
    tsv = '\n'.join(tsv_lines) + '\n'
    inc_lines = [
        '/* Auto-generated by tools/build_lexicon.py from data/curated.tsv and',
        ' * @pinyin-pro/data 1.3.1 complete.json. Do not edit by hand. */',
        'static const char *const PY9_LEXICON_LINES[] = {',
    ]
    for line in tsv_lines:
        inc_lines.append('    ' + json.dumps(line + '\n', ensure_ascii=False) + ',')
    inc_lines.append('    NULL')
    inc_lines.append('};')
    inc = '\n'.join(inc_lines) + '\n'
    return tsv, inc


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='path to @pinyin-pro/data complete.json')
    parser.add_argument('--download', action='store_true', help='download pinned package into data/cache')
    parser.add_argument('--check', action='store_true', help='verify generated files are up to date')
    args = parser.parse_args()
    if args.download:
        tarball = download_source(DATA_DIR / 'cache' / 'pinyin-pro-data-1.3.1.tgz')
        source = extract_source(tarball)
    elif args.source:
        source = args.source
    else:
        parser.error('provide --source PATH or --download')
    whitelist = load_whitelist()
    merged = load_source(source, whitelist)
    curated = load_curated()
    for key, weight in curated.items():
        if not all(ch in whitelist for ch in key[0]):
            raise SystemExit(f'curated entry contains a character outside the level-1 whitelist: {key[0]}')
        merged[key] = max(merged.get(key, 0.0), weight)
    entries = sorted(((text, pinyin, weight) for (text, pinyin), weight in merged.items()), key=lambda x: (-x[2], x[0], x[1]))
    tsv, inc = render(entries)
    if args.check:
        ok = LEXICON_PATH.exists() and LEXICON_PATH.read_text(encoding='utf-8') == tsv
        ok = ok and EMBED_PATH.exists() and EMBED_PATH.read_text(encoding='utf-8') == inc
        print('generated files are up to date' if ok else 'generated files differ; rebuild required')
        return 0 if ok else 1
    LEXICON_PATH.write_text(tsv, encoding='utf-8', newline='\n')
    EMBED_PATH.parent.mkdir(parents=True, exist_ok=True)
    EMBED_PATH.write_text(inc, encoding='utf-8', newline='\n')
    counts: dict[int, int] = defaultdict(int)
    for text, _, _ in entries:
        counts[len(text)] += 1
    print(f'wrote {LEXICON_PATH.relative_to(ROOT)} and {EMBED_PATH.relative_to(ROOT)}: {len(entries)} entries')
    print('by text length:', dict(sorted(counts.items())))
    print(f'tsv bytes: {len(tsv.encode("utf-8"))}; inc bytes: {len(inc.encode("utf-8"))}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
