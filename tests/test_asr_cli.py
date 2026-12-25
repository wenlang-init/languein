#!/usr/bin/env python3
"""Black-box integration tests for the asr_cli executable (whisper.cpp backend)."""
from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLI = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / 'build' / 'ucrt64' / 'asr_cli.exe')
FAILURES: list[str] = []
CHECKS = 0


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


def recognized_text(output: str) -> str | None:
    m = re.search(r'^识别结果：(.*)$', output, re.MULTILINE)
    return m.group(1) if m else None


def test_version_and_help() -> None:
    out, _ = text_of(run_cli('--version'))
    check(out.strip() == 'asr 1.0.0', f'unexpected version output: {out!r}')
    r = run_cli('--help')
    out, err = text_of(r)
    check(r.returncode == 0, f'help exit code {r.returncode}: {err}')
    for needle in ('用法', '--file', '--demo', '--mic', '--language', '--beam', 'whisper.cpp', 'MIT', 'OpenAI'):
        check(needle in out, f'help should mention {needle}')
    r = run_cli()
    out, _ = text_of(r)
    check(r.returncode == 0 and '用法' in out, 'no arguments should print usage')


def test_file_recognition() -> None:
    r = run_cli('--file', 'audio/asr_demo.wav')
    out, err = text_of(r)
    check(r.returncode == 0, f'--file asr_demo.wav exit code {r.returncode}: {err}')
    check('识别对象：audio/asr_demo.wav' in out, 'should print the recognised file path')
    check('原始音频：16000 Hz，1 声道；识别输入：3.46 s（16 kHz 单声道）' in out, f'should print audio metadata: {out[:200]!r}')
    check(recognized_text(out) == '你好，欢迎使用语音输入。', f'asr_demo.wav transcription mismatch: {recognized_text(out)!r}')
    check('语言：zh（whisper 语言编号 1）' in out, 'should report Chinese language id 1')
    m = re.search(r'^推理耗时：([0-9.]+) s$', out, re.MULTILINE)
    check(m is not None and float(m.group(1)) > 0.0, 'should report positive inference time')

    r = run_cli('--file', 'audio/weather.wav', '--language', 'auto')
    out, err = text_of(r)
    check(r.returncode == 0, f'weather.wav --language auto exit code {r.returncode}: {err}')
    check(recognized_text(out) == '今天天气很好。', f'weather.wav transcription mismatch: {recognized_text(out)!r}')
    check('语言：zh（whisper 语言编号 1）' in out, 'auto language detection should identify zh for the weather clip')

    r = run_cli('--file', 'audio/meeting.wav')
    out, err = text_of(r)
    check(r.returncode == 0, f'meeting.wav exit code {r.returncode}: {err}')
    check(recognized_text(out) == '明天上午9点开会。', f'meeting.wav transcription mismatch: {recognized_text(out)!r}')

    r = run_cli('--file', 'audio/settings.wav', '--beam', '2', '--threads', '4')
    out, err = text_of(r)
    check(r.returncode == 0, f'settings.wav --beam 2 --threads 4 exit code {r.returncode}: {err}')
    check(recognized_text(out) == '请打开设置。', f'settings.wav beam=2 transcription mismatch: {recognized_text(out)!r}')


def test_demo() -> None:
    r = run_cli('--demo', timeout=90.0)
    out, err = text_of(r)
    check(r.returncode == 0, f'demo exit code {r.returncode}: {err}')
    for needle in ('== asr 1.0.0 离线语音识别演示', 'whisper.cpp + ggml-small-q5_1', 'asr_demo.wav',
                   '参考文本：你好，欢迎使用语音输入。', '识别结果：你好，欢迎使用语音输入。',
                   'weather.wav', '参考文本：今天天气很好。', '识别结果：今天天气很好。',
                   'offline.wav', '参考文本：手写输入和语音输入都是离线的。', '识别结果：手写输入和语音输入都是离线的。',
                   'settings.wav', '参考文本：请打开设置。', '识别结果：请打开设置。',
                   '演示结束：4 段中 4 段与参考文本逐字一致'):
        check(needle in out, f'demo output should contain {needle}')


def test_invalid_inputs() -> None:
    r = run_cli('--file', 'audio/no-such-file-xyz.wav')
    out, err = text_of(r)
    check(r.returncode == 2 and '无法读取音频文件' in err, f'missing WAV should fail cleanly: rc={r.returncode} err={err!r}')

    with tempfile.TemporaryDirectory() as tmp:
        bad = Path(tmp) / 'not-a-wav.wav'
        bad.write_bytes(b'this is definitely not a RIFF/WAVE file')
        r = run_cli('--file', str(bad))
        out, err = text_of(r)
        check(r.returncode == 2 and '无法读取音频文件' in err, f'malformed WAV should fail cleanly: rc={r.returncode} err={err!r}')

    r = run_cli('--file', 'audio/asr_demo.wav', '--model', 'Z:/asr-no-such-dir/no-model.bin')
    out, err = text_of(r)
    check(r.returncode == 2 and '无法创建引擎' in err and 'whisper.cpp' in err, f'missing model should fail clearly: rc={r.returncode} err={err!r}')

    r = run_cli('--file', 'audio/asr_demo.wav', env_extra={'ASR_WHISPER_MODEL': 'Z:/asr-no-such-dir/no-model.bin'})
    out, err = text_of(r)
    check(r.returncode == 2 and '无法创建引擎' in err, f'bad ASR_WHISPER_MODEL env should fail clearly: rc={r.returncode} err={err!r}')

    for args in (('--unknown',), ('--beam', '9', '--file', 'audio/asr_demo.wav'), ('--beam', '-1', '--file', 'audio/asr_demo.wav'),
                 ('--threads', '-2', '--file', 'audio/asr_demo.wav'), ('--limit', '3'), ('--file',), ('--demo', '--mic')):
        r = run_cli(*args)
        check(r.returncode == 2, f'arguments {args} should be rejected with exit code 2 (got {r.returncode})')


def main() -> int:
    print(f'ASR CLI integration tests: {CLI}')
    tests = [test_version_and_help, test_file_recognition, test_demo, test_invalid_inputs]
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
