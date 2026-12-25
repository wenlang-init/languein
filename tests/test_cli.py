#!/usr/bin/env python3
"""Black-box integration tests for the pinyin9_cli demo executable."""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLI = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / 'build' / 'ucrt64' / 'pinyin9_cli.exe')
FAILURES: list[str] = []
CHECKS = 0


def run_cli(*args: str, stdin: str | None = None, timeout: float = 30.0) -> subprocess.CompletedProcess[bytes]:
    env = os.environ.copy()
    env['PYTHONIOENCODING'] = 'utf-8'
    return subprocess.run(
        [CLI, *args],
        input=None if stdin is None else stdin.encode('utf-8'),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        cwd=ROOT,
        env=env,
        timeout=timeout,
        check=False,
    )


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


def test_completion() -> None:
    r = run_cli('--query', '9466', '--limit', '8')
    out, err = text_of(r)
    check(r.returncode == 0, f'completion exit code {r.returncode}: {err}')
    check('[1] 中 ' in out, '9466 top candidate should be 中 (smart completion)')
    check('[2] 中国 ' in out, '9466 should also complete the whole word 中国')
    check('智能补齐' in out, 'completion candidates must be labelled')
    check('94664486' in out and 'zhong guo' in out, 'completed digits/pinyin should be exposed')
    check('銆' not in out and '锛' not in out, 'mojibake entries must not leak into candidates')


def test_exact_and_sentence() -> None:
    out, err = text_of(run_cli('--query', '962464', '--limit', '5'))
    check('[1] 我爱你 ' in out and 'wo ai ni' in out and '精确' in out,
          f'sentence 我爱你 should rank first: {err}')
    out, err = text_of(run_cli('--query', '5468426842674436426', '--limit', '4'))
    check('[1] 今天天气很好 ' in out and '精确' in out,
          f'sentence 今天天气很好 should rank first: {err}')


def test_fuzzy() -> None:
    out, err = text_of(run_cli('--query', '64427', '--limit', '5'))
    check('[1] 你好 ' in out and '纠错' in out and '64426' in out,
          f'64427 should correct to 你好: {err}')
    out, _ = text_of(run_cli('--query', '64427', '--limit', '20', '--no-fuzzy'))
    check('纠错' not in out, '--no-fuzzy must remove fuzzy candidates')
    out, _ = text_of(run_cli('--query', '64426', '--limit', '20', '--force-fuzzy'))
    check('纠错' in out and '[1] 你好 ' in out, '--force-fuzzy should append fuzzy candidates after exact 你好')


def test_options_and_errors() -> None:
    out, _ = text_of(run_cli('--query', '9466', '--limit', '32', '--no-completion'))
    check('智能补齐' not in out and '[1] 一末 ' in out, '--no-completion should only leave exact candidates')
    r = run_cli('--query', '1')
    out, err = text_of(r)
    check(r.returncode == 2 and 'invalid digit' in err, 'invalid digit should fail with exit code 2')
    r = run_cli('--query', '94', '--limit', '0')
    check(r.returncode == 2, '--limit 0 should be rejected')
    r = run_cli('--unknown')
    check(r.returncode == 2, 'unknown option should be rejected')
    out, err = text_of(run_cli('--help'))
    check('用法' in out and '--query' in out, 'help should describe usage')
    out, err = text_of(run_cli('--version'))
    check(out.strip() == 'pinyin9 1.0.0', f'unexpected version output: {out!r}')


def test_empty_query_predictions() -> None:
    out, err = text_of(run_cli('--query', '', '--limit', '5'))
    check('[1] 你好 ' in out and '下一词预测' in out, f'empty query should return starters: {err}')


def test_cold_vs_context_interactive() -> None:
    cold, err = text_of(run_cli('--limit', '5', stdin='62\nq\n'))
    check('[1] 那 ' in cold, f'cold 62 should rank 那 first: {err}')
    context, err = text_of(run_cli('--limit', '6', stdin='64426\n#1\n62\nq\n'))
    check('已上屏：你好' in context and '当前文本：你好' in context, f'#1 should commit 你好: {err}')
    check('  下一词推荐（#序号可上屏，再按一次可连续选择）：\n  [1] 吗 ' in context,
          'after committing 你好, next-word prediction should lead with 吗')
    idx = context.find('已上屏：你好')
    after = context[idx:] if idx >= 0 else ''
    check('候选（输入 62；#序号上屏）：\n  [1] 吗 ' in after,
          'context 62 should rank 吗 first after committing 你好')
    check('  [2] 那 ' in after, 'context 62 should still offer 那 as an exact alternative')


def test_repl_continuous_selection_and_reset() -> None:
    r = run_cli('--limit', '6', stdin='64426\n#1\n#1\nq\n')
    out, err = text_of(r)
    check(r.returncode == 0, f'interactive exit code {r.returncode}: {err}')
    check('当前文本：你好吗' in out, 'second #1 should commit the predicted 吗 without retyping digits')
    r = run_cli('--limit', '5', stdin='64426\n#1\nr\n62\nq\n')
    out, err = text_of(r)
    check(r.returncode == 0 and '已重置上下文与屏幕' in out and '[1] 那 ' in out,
          'r should clear context so 62 returns to cold-start ranking')
    check('q' not in err, 'no stderr expected during normal interactive session')


def test_demo() -> None:
    r = run_cli('--demo', timeout=60.0)
    out, err = text_of(r)
    check(r.returncode == 0, f'demo exit code {r.returncode}: {err}')
    for needle in ('功能演示', '智能补齐', '纠错', '演示结束', '词库统计'):
        check(needle in out, f'demo output should contain {needle}')
    check('一銆' not in out and '哈萨' not in out.split('演示结束')[0].split('[5]')[-1].split('[6]')[0],
          'demo typo section should lead with a genuine correction, not lexicon noise')


def main() -> int:
    print(f'pinyin9 CLI integration tests: {CLI}')
    tests = [
        test_completion,
        test_exact_and_sentence,
        test_fuzzy,
        test_options_and_errors,
        test_empty_query_predictions,
        test_cold_vs_context_interactive,
        test_repl_continuous_selection_and_reset,
        test_demo,
    ]
    for test in tests:
        before = len(FAILURES)
        try:
            test()
        except Exception as exc:  # noqa: BLE001 - report and continue
            FAILURES.append(f'{test.__name__}: {exc}')
            print(f'  [FAIL] {test.__name__}: {exc}')
        print(f"{test.__name__:<42} {'PASS' if len(FAILURES) == before else 'FAIL'}")
    print(f'\n{CHECKS} checks, {len(FAILURES)} failure(s)')
    return 0 if not FAILURES else 1


if __name__ == '__main__':
    sys.exit(main())
