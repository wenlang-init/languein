#!/usr/bin/env python3
"""Black-box integration tests for the t26_cli demo executable."""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLI = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / 'build' / 'ucrt64' / 't26_cli.exe')
FAILURES: list[str] = []
CHECKS = 0


def run_cli(*args: str, stdin: str | None = None, timeout: float = 30.0) -> subprocess.CompletedProcess[bytes]:
    env = os.environ.copy()
    env['PYTHONIOENCODING'] = 'utf-8'
    return subprocess.run([CLI, *args], input=None if stdin is None else stdin.encode('utf-8'),
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, cwd=ROOT, env=env,
                          timeout=timeout, check=False)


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


def test_full_and_completion() -> None:
    out, err = text_of(run_cli('--query', 'zhongguo', '--limit', '5'))
    check('[1] 中国 ' in out and 'zhong guo' in out and 'zhongguo' in out and '精确' in out,
          f'zhongguo should lead with exact 中国: {err}')
    out, err = text_of(run_cli('--query', 'zhonggu', '--limit', '5'))
    check('[1] 中国 ' in out and '智能补齐' in out and '键: zhongguo' in out,
          f'zhonggu should complete 中国 via zhongguo: {err}')
    out, err = text_of(run_cli('--query', 'niha', '--limit', '5'))
    check('[1] 你好 ' in out and '智能补齐' in out and '键: nihao' in out,
          f'niha should complete 你好 via nihao: {err}')
    out, err = text_of(run_cli('--query', 'zhongguoren', '--limit', '5'))
    check('[1] 中国人 ' in out and '精确' in out, f'zhongguoren should lead with 中国人: {err}')


def test_abbreviation_and_mixed() -> None:
    out, err = text_of(run_cli('--query', 'zg', '--limit', '5'))
    check('[1] 中国 ' in out and '键: zg' in out and '简拼/混拼' in out,
          f'zg should match 中国 as abbreviation: {err}')
    out, err = text_of(run_cli('--query', 'nh', '--limit', '5'))
    check('[1] 你好 ' in out and '键: nh' in out and '简拼/混拼' in out,
          f'nh should match 你好 as abbreviation: {err}')
    out, err = text_of(run_cli('--query', 'zhongg', '--limit', '5'))
    check('[1] 中国 ' in out and '键: zhongg' in out and '简拼/混拼' in out,
          f'zhongg should match 中国 as mixed spelling: {err}')
    out, err = text_of(run_cli('--query', 'zguo', '--limit', '5'))
    check('[1] 中国 ' in out and '键: zguo' in out and '简拼/混拼' in out,
          f'zguo should match 中国 as mixed spelling: {err}')


def test_boundaries_and_fuzzy() -> None:
    out, err = text_of(run_cli('--query', "xi'an", '--limit', '10'))
    check('[1] 西安 ' in out and '[1] 西安 ' in out.split('候选')[1], f"xi'an should lead with 西安: {err}")
    check('] 先 ' not in out, "xi'an must not contain 先 because of the syllable boundary")
    out, _ = text_of(run_cli('--query', 'xian', '--limit', '20'))
    check('] 先 ' in out and '] 西安 ' in out, 'xian without boundary should offer both 先 and 西安')
    out, err = text_of(run_cli('--query', 'zhonhguo', '--limit', '5'))
    check('[1] 中国 ' in out and '纠错' in out and '键: zhongguo' in out,
          f'zhonhguo should be corrected to 中国: {err}')
    out, err = text_of(run_cli('--query', 'nihap', '--limit', '5'))
    check('[1] 你好 ' in out and '纠错' in out and '键: nihao' in out,
          f'nihap should be corrected to 你好: {err}')
    out, _ = text_of(run_cli('--query', 'zhonhguo', '--limit', '10', '--no-fuzzy'))
    check('纠错' not in out, '--no-fuzzy must remove fuzzy candidates')
    out, _ = text_of(run_cli('--query', 'zhongguo', '--limit', '20', '--force-fuzzy'))
    check('纠错' in out and '[1] 中国 ' in out, '--force-fuzzy appends fuzzy candidates after exact 中国')


def test_options_and_errors() -> None:
    out, _ = text_of(run_cli('--query', 'zhongg', '--limit', '10', '--no-abbreviation', '--no-fuzzy'))
    check('[1] 中国 ' in out and '智能补齐' in out and '简拼/混拼' not in out,
          '--no-abbreviation should treat zhongg as a full-pinyin prefix completion')
    out, _ = text_of(run_cli('--query', 'zg', '--limit', '10', '--no-abbreviation', '--no-fuzzy'))
    check('（无候选）' in out, '--no-abbreviation with zg should have no candidate')
    out, _ = text_of(run_cli('--query', 'zhonggu', '--limit', '10', '--no-completion', '--no-fuzzy'))
    check('智能补齐' not in out and '[1] 中故 ' in out, '--no-completion should only leave exact matches')
    r = run_cli('--query', 'zhong1')
    out, err = text_of(r)
    check(r.returncode == 2 and 'invalid letter' in err, 'invalid letter should fail with exit code 2')
    r = run_cli('--query', 'zhongguo', '--limit', '0')
    check(r.returncode == 2, '--limit 0 should be rejected')
    r = run_cli('--unknown')
    check(r.returncode == 2, 'unknown option should be rejected')
    out, _ = text_of(run_cli('--help'))
    check('用法' in out and '--query' in out, 'help should describe usage')
    out, _ = text_of(run_cli('--version'))
    check(out.strip() == 't26 1.0.0', f'unexpected version output: {out!r}')


def test_empty_query_predictions() -> None:
    out, err = text_of(run_cli('--query', '', '--limit', '5'))
    check('[1] 你好 ' in out and '下一词预测' in out, f'empty query should return starters: {err}')


def test_interactive_prediction_and_reset() -> None:
    out, err = text_of(run_cli('--limit', '6', stdin='nihao\n#1\nq\n'))
    check('已上屏：你好' in out and '当前文本：你好' in out, f'#1 should commit 你好: {err}')
    idx = out.find('已上屏：你好')
    after = out[idx:] if idx >= 0 else ''
    check('  下一词推荐（#序号上屏）：\n  [1] 吗 ' in after, 'after 你好, predictions should lead with 吗')
    out, err = text_of(run_cli('--limit', '6', stdin='nihao\n#1\n#1\nq\n'))
    check('当前文本：你好吗' in out, f'second #1 should commit the predicted 吗: {err}')
    out, err = text_of(run_cli('--limit', '5', stdin='zhongguo\n#1\nzg\nr\nma\nq\n'))
    check('已重置上下文与屏幕' in out and '[1] 吗 ' in out, f'r should reset context: {err}')


def test_demo() -> None:
    r = run_cli('--demo', timeout=60.0)
    out, err = text_of(r)
    check(r.returncode == 0, f'demo exit code {r.returncode}: {err}')
    for needle in ('全键盘', '全拼', '简拼', '混拼', '智能补齐', '纠错', '演示结束'):
        check(needle in out, f'demo output should contain {needle}')
    check('一銆' not in out and '锛' not in out, 'demo must not contain mojibake lexicon entries')


def main() -> int:
    print(f'T26 CLI integration tests: {CLI}')
    tests = [
        test_full_and_completion,
        test_abbreviation_and_mixed,
        test_boundaries_and_fuzzy,
        test_options_and_errors,
        test_empty_query_predictions,
        test_interactive_prediction_and_reset,
        test_demo,
    ]
    for test in tests:
        before = len(FAILURES)
        try:
            test()
        except Exception as exc:  # noqa: BLE001
            FAILURES.append(f'{test.__name__}: {exc}')
            print(f'  [FAIL] {test.__name__}: {exc}')
        print(f"{test.__name__:<42} {'PASS' if len(FAILURES) == before else 'FAIL'}")
    print(f'\n{CHECKS} checks, {len(FAILURES)} failure(s)')
    return 0 if not FAILURES else 1


if __name__ == '__main__':
    sys.exit(main())
