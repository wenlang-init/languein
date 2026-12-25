#!/usr/bin/env python3
"""Black-box integration tests for hwr_cli (PP-OCRv6 + ONNX Runtime backend)."""
from __future__ import annotations

import os
import random
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLI = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / 'build' / 'ucrt64' / 'hwr_cli.exe')
FAILURES: list[str] = []
CHECKS = 0
CAND_RE = re.compile(r'^\s*\[(\d+)\] (\S+) \| confidence=([\d.]+)% \| distance=([\d.]+) \| 笔画 (\d+)/(\d+) \| (.+)$')


def run_cli(*args: str, timeout: float = 60.0, env_extra: dict[str, str] | None = None) -> subprocess.CompletedProcess[bytes]:
    env = os.environ.copy()
    env['PYTHONIOENCODING'] = 'utf-8'
    if env_extra:
        env.update(env_extra)
    return subprocess.run([CLI, *args], stdout=subprocess.PIPE, stderr=subprocess.PIPE, cwd=ROOT,
                          env=env, timeout=timeout, check=False)


def text_of(result: subprocess.CompletedProcess[bytes]) -> tuple[str, str]:
    stdout = result.stdout.decode('utf-8', errors='replace').replace('\r\n', '\n')
    stderr = result.stderr.decode('utf-8', errors='replace').replace('\r\n', '\n')
    return stdout, stderr


def check(condition: bool, message: str) -> None:
    global CHECKS
    CHECKS += 1
    if not condition:
        FAILURES.append(message)
        print(f'  [FAIL] {message}')


def template_lines(character: str) -> list[str]:
    r = run_cli('--template', character)
    out, err = text_of(r)
    check(r.returncode == 0, f'--template {character} exit code {r.returncode}: {err}')
    return [line for line in out.splitlines() if line and not line.startswith('#')]


def candidate_lines(output: str) -> list[str]:
    return [line for line in output.splitlines() if line.strip().startswith('[')]


def parse_candidates(output: str) -> list[tuple[int, str, float, float, int, int, str]]:
    parsed = []
    for line in candidate_lines(output):
        m = CAND_RE.match(line)
        if not m:
            FAILURES.append(f'candidate line does not match format: {line!r}')
            continue
        parsed.append((int(m.group(1)), m.group(2), float(m.group(3)), float(m.group(4)),
                       int(m.group(5)), int(m.group(6)), m.group(7).strip()))
    return parsed


def query_template(character: str, *extra: str) -> tuple[str, str, subprocess.CompletedProcess[bytes]]:
    lines = template_lines(character)
    r = run_cli('--query', '; '.join(lines), *extra)
    out, err = text_of(r)
    return out, err, r


def test_version_and_help() -> None:
    out, _ = text_of(run_cli('--version'))
    check(out.strip() == 'hwr 2.0.0', f'unexpected version output: {out!r}')
    r = run_cli('--help')
    out, err = text_of(r)
    check(r.returncode == 0, f'help exit code {r.returncode}: {err}')
    check('用法' in out and '--template' in out and '--query' in out and '--exact-only' in out, 'help should describe usage')
    check('PP-OCRv6' in out and 'ONNX Runtime' in out and 'Apache-2.0' in out and 'MIT' in out, 'help should name the third-party backend and licenses')
    check('Arphic' in out and 'ARPHICPL.TXT' in out, 'help should mention sample template data license')
    r = run_cli()
    out, _ = text_of(r)
    check(r.returncode == 0 and '用法' in out, 'no arguments should print usage')


def test_template_query_and_file() -> None:
    r = run_cli('--template', '中')
    header, err = text_of(r)
    check('coordinates 0..1' in header and '4 strokes' in header, f'template header should describe format: {header[:120]!r}')
    lines = template_lines('中')
    check(len(lines) == 4, f'--template 中 should output 4 stroke lines, got {len(lines)}')
    check(all(len(line.split()) == 16 for line in lines), 'each template stroke line should contain 16 points')
    # Templates were converted from hanzi-writer's y-up medians: in 三 the first stroke is the top horizontal.
    san = template_lines('三')
    avg_y = [sum(float(pt.split(',')[1]) for pt in line.split()) / 16.0 for line in san]
    check(len(san) == 3 and avg_y[0] < avg_y[1] < avg_y[2], f'三 template should be upright (top to bottom y increasing), got averages {avg_y}')

    inline = '; '.join(lines)
    out, err = text_of(run_cli('--query', inline))
    check('候选（输入 4 笔，显示 10 个；按模型置信度降序）' in out, f'query should report 4 input strokes and confidence ordering: {err}')
    cands = parse_candidates(out)
    check(len(cands) == 10, f'default candidate limit is 10, got {len(cands)}')
    if cands:
        check(cands[0][1] == '中' and cands[0][2] >= 99.0 and cands[0][4:7] == (4, 4, 'complete'), f'template strokes of 中 should recognize 中 first: {cands[0]}')
    check('  [2] 申 |' in out, 'second candidate for 中 should be 申')
    check(all(0.0 <= c[2] <= 100.0 and 0.0 <= c[3] <= 1.0 and abs(c[3] - (1.0 - c[2] / 100.0)) < 0.0011 for c in cands), 'distance should equal 1 - confidence')

    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / 'zhong.txt'
        path.write_text('# stroke data for 中\n' + '\n'.join(lines) + '\n', encoding='utf-8')
        out, err = text_of(run_cli('--file', str(path)))
        check('  [1] 中 |' in out and 'complete' in out, f'--file with template strokes should recognize 中: {err}')
    out, _ = text_of(run_cli('--query', inline, '--limit', '3'))
    cands = parse_candidates(out)
    check(len(cands) == 3, f'--limit 3 should print 3 candidates, got {len(cands)}')
    check([c[0] for c in cands] == [1, 2, 3] and cands[0][1] == '中', 'candidates should be numbered in order')
    out, _ = text_of(run_cli('--query', inline, '--limit', '32'))
    check(len(parse_candidates(out)) == 32, '--limit 32 should print 32 candidates')
    scores = [c[2] for c in parse_candidates(out)]
    check(all(scores[i] >= scores[i + 1] for i in range(len(scores) - 1)), 'candidates should be sorted by confidence descending')


def test_exact_only_and_partial() -> None:
    lines = template_lines('中')
    first_two = '; '.join(lines[:2])
    out, err = text_of(run_cli('--query', first_two))
    check('stroke count differs' in out, f'two strokes of 中 should include stroke-count-mismatch candidates: {err}')
    cands = parse_candidates(out)
    check(bool(cands) and cands[0][1] == '口' and cands[0][2] > 20.0, f'first two strokes of 中 should lead with 口 with clear confidence: {cands[:1]}')
    check(cands[0][4:7] == (2, 3, 'stroke count differs'), f'口 should report 2 input strokes vs 3 template strokes: {cands[0]}')
    check(len(cands) == 10 and all(c[4] == 2 for c in cands), 'every partial candidate should report 2 input strokes')
    check(any(c[5] == 0 and c[6] == 'no template' for c in cands), 'characters outside the sample template library should be marked no template')

    out, err = text_of(run_cli('--query', first_two, '--exact-only', '--limit', '32'))
    cands = parse_candidates(out)
    check(len(cands) == 19, f'exactly 19 templates have 2 strokes, got {len(cands)}')
    check(all(c[4] == 2 and c[5] == 2 and c[6] == 'complete' for c in cands), '--exact-only with two strokes must only return complete 2/2 candidates')
    check('no template' not in out and 'stroke count differs' not in out, '--exact-only must not return incomplete or unknown-template candidates')

    out, _ = text_of(run_cli('--query', '; '.join(lines), '--exact-only', '--limit', '32'))
    cands = parse_candidates(out)
    check(bool(cands) and cands[0][1] == '中' and cands[0][4:7] == (4, 4, 'complete'), '--exact-only on full 中 should lead with 中 (4/4 complete)')
    check(all(c[5] == 4 and c[6] == 'complete' for c in cands), '--exact-only on full 中 should only return 4-stroke templates')


def test_other_characters() -> None:
    for ch, strokes in (('国', 8), ('你', 7), ('好', 6), ('手', 4), ('我', 7), ('道', 12), ('警', 19)):
        lines = template_lines(ch)
        check(len(lines) == strokes, f'{ch} should have {strokes} template strokes, got {len(lines)}')
        out, err, r = query_template(ch)
        check(r.returncode == 0, f'query for {ch} exit code {r.returncode}: {err}')
        cands = parse_candidates(out)
        check(bool(cands) and cands[0][1] == ch and cands[0][2] >= 90.0 and cands[0][6] == 'complete',
              f'{ch} template should recognize {ch} first with high confidence: {cands[:1]}')
        check(all(c[5] != strokes or c[6] == 'complete' for c in cands), f'{ch}: complete flag should agree with template stroke count')


def test_invariance() -> None:
    lines = template_lines('国')
    # Reverse stroke order and direction of every stroke: the image-based model should not care.
    reversed_lines = []
    for line in lines:
        pts = line.split()[::-1]
        reversed_lines.append(' '.join(pts))
    out, err = text_of(run_cli('--query', '; '.join(reversed_lines[::-1])))
    cands = parse_candidates(out)
    check(bool(cands) and cands[0][1] == '国' and cands[0][2] >= 90.0, f'reversed stroke order/direction of 国 should still recognize 国: {err} {cands[:1]}')
    # Scale by 4.32 and translate by (-120, +77): recognition must be scale/translation invariant.
    transformed = []
    for line in lines:
        pts = []
        for token in line.split():
            x, y = (float(v) for v in token.split(','))
            pts.append(f'{x * 432.0 - 120.0:.3f},{y * 432.0 + 77.0:.3f}')
        transformed.append(' '.join(pts))
    out, err = text_of(run_cli('--query', '; '.join(transformed)))
    cands = parse_candidates(out)
    check(bool(cands) and cands[0][1] == '国' and cands[0][2] >= 90.0, f'scaled/translated 国 should still recognize 国: {err} {cands[:1]}')
    # Add small per-point jitter: still recognizes 中.
    zhong = template_lines('中')
    rng = random.Random(20261225)
    jittered = []
    for line in zhong:
        pts = []
        for token in line.split():
            x, y = (float(v) for v in token.split(','))
            pts.append(f'{x * 300.0 + 150.0 + rng.uniform(-6.0, 6.0):.3f},{y * 300.0 + 150.0 + rng.uniform(-6.0, 6.0):.3f}')
        jittered.append(' '.join(pts))
    out, err = text_of(run_cli('--query', '; '.join(jittered)))
    cands = parse_candidates(out)
    check(bool(cands) and cands[0][1] == '中' and cands[0][2] >= 90.0, f'jittered 中 should still recognize 中: {err} {cands[:1]}')


def test_invalid_inputs() -> None:
    r = run_cli('--query', 'abc')
    out, err = text_of(r)
    check(r.returncode == 2 and '笔迹解析失败' in err, 'non-numeric query should fail with exit code 2')
    r = run_cli('--query', '10,20 30,40')
    check(r.returncode == 0, 'a single stroke with two points is valid input and should be recognized')
    r = run_cli('--query', '42,-7')
    check(r.returncode == 0, 'a single-point dot is valid input and should be recognized without crashing')
    r = run_cli('--query', '')
    check(r.returncode == 2, 'empty query should be rejected')
    r = run_cli('--query', '1,2,3')
    check(r.returncode == 2, 'malformed point should be rejected')
    r = run_cli('--query', 'nan,2')
    check(r.returncode == 2, 'non-finite coordinate should be rejected')
    r = run_cli('--template', '龘')
    check(r.returncode == 2, 'unknown template character should be rejected')
    r = run_cli('--limit', '0', '--query', '1,2')
    check(r.returncode == 2, '--limit 0 should be rejected')
    r = run_cli('--unknown')
    check(r.returncode == 2, 'unknown option should be rejected')
    r = run_cli('--file', 'no-such-file-xyz.txt')
    check(r.returncode == 2, 'missing file should be rejected')
    too_many = '; '.join(['1,2 3,4'] * 25)
    r = run_cli('--query', too_many)
    check(r.returncode == 2, 'more than 24 strokes should be rejected')


def test_backend_failure_diagnostics() -> None:
    # Explicitly point the runtime loader at a missing DLL: engine creation must fail cleanly with exit code 2.
    r = run_cli('--query', '10,20 50,22 90,25', env_extra={'HWR_ORT_DLL': 'Z:/hwr-no-such-dir/onnxruntime.dll'})
    out, err = text_of(r)
    check(r.returncode == 2 and '无法创建引擎' in err and 'onnxruntime' in err, f'missing ONNX Runtime should be reported clearly: rc={r.returncode} err={err!r}')
    # Explicitly point the model lookup at a missing file.
    r = run_cli('--query', '10,20 50,22 90,25', env_extra={'HWR_PPOCR_MODEL': 'Z:/hwr-no-such-dir/no-such-model.onnx'})
    out, err = text_of(r)
    check(r.returncode == 2 and '无法创建引擎' in err and 'PP-OCRv6' in err, f'missing model should be reported clearly: rc={r.returncode} err={err!r}')
    r = run_cli('--demo', env_extra={'HWR_ORT_DLL': 'Z:/hwr-no-such-dir/onnxruntime.dll'})
    out, err = text_of(r)
    check(r.returncode == 2 and err.strip() != '', 'demo should also fail cleanly when the runtime is missing')


def test_demo() -> None:
    r = run_cli('--demo', timeout=90.0)
    out, err = text_of(r)
    check(r.returncode == 0, f'demo exit code {r.returncode}: {err}')
    for needle in ('识别后端：PP-OCRv6 small', '中（4 笔）→ 首选 中', '国（8 笔）→ 首选 国', '你（7 笔）→ 首选 你', '好（6 笔）→ 首选 好',
                   '我（7 笔）→ 首选 我', '手（4 笔）→ 首选 手', '带随机抖动与仿射变换', '边写边识别', '只保留模板笔画数与输入相同的候选', '演示结束'):
        check(needle in out, f'demo output should contain {needle}')
    check('首选 你，置信度 100.0%' in out, 'jittered 你 should still be recognized with ~100% confidence')


def main() -> int:
    print(f'HWR CLI integration tests: {CLI}')
    tests = [test_version_and_help, test_template_query_and_file, test_exact_only_and_partial,
             test_other_characters, test_invariance, test_invalid_inputs, test_backend_failure_diagnostics, test_demo]
    for test in tests:
        before = len(FAILURES)
        try:
            test()
        except Exception as exc:  # noqa: BLE001
            FAILURES.append(f'{test.__name__}: {exc}')
            print(f'  [FAIL] {test.__name__}: {exc}')
        print(f"{test.__name__:<40} {'PASS' if len(FAILURES) == before else 'FAIL'}")
    print(f'\n{CHECKS} checks, {len(FAILURES)} failure(s)')
    return 0 if not FAILURES else 1


if __name__ == '__main__':
    sys.exit(main())
