# asr 测试报告 — 1.0.0（whisper.cpp + Whisper small q5_1）

- 日期：2026-12-25（Asia/Shanghai）
- 版本：asr 1.0.0
- 平台：Windows x64，PowerShell 7.7.1
- 编译器：UCRT64 GCC/G++ 16.2.0；CMake 4.4.5、Ninja 1.13.2、CTest 4.4.5（UCRT64）
- 识别库：whisper.cpp v1.9.6（MIT，内嵌源码子集，静态链接；CPU 后端 AVX2/FMA/F16C/BMI2/SSE4.2）
- 模型：Whisper small q5_1 ggml，`models/whisper/ggml-small-q5_1.bin`，190,085,487 字节，SHA-256 `ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb`
- 测试语音：`audio/` 下 6 段 Windows SAPI（Microsoft Huihui Desktop，zh-CN）合成朗读语音（非真人录音）
- Python 3.14（仅 CLI 黑盒测试）

本报告数字均来自本机实际执行。语音准确率仅基于 SAPI 合成语音，不代表真实麦克风/嘈杂环境/口音人群。

## 1. 结论摘要

| 验证项 | 结果 |
|---|---|
| 干净目录 UCRT64 Release 配置并构建全部引擎（含 asr 与 whisper.cpp） | 成功，**90 个 Ninja 构建步骤**，**GCC 编译告警 0**（配置阶段有 2 条来自第三方 whisper.cpp 的 CMake 提示） |
| CTest 全部测试 | **12/12 通过**，总耗时 **101.74 s** |
| asr C 单元测试 | **155 项检查，0 失败**（22.60 s） |
| asr CLI 黑盒测试 | **52 项检查，0 失败**（27.49 s） |
| asr GUI 自测 | **20 项检查，0 失败**（11.63 s；隐藏窗口 + 按钮消息 + 示例 WAV，不访问麦克风） |
| 6 段示例语音识别（默认配置） | 5 段逐字一致；`meeting.wav` 输出“明天上午9点开会。”（参考“九点”，语义一致、数字写法不同） |
| `--demo` 4 段 | 4/4 与参考文本逐字一致 |
| 自动语言检测 `--language auto` | weather.wav 判定 zh 并正确转写“今天天气很好。”（约 6.87 s，含检测编码） |
| 束搜索 / 指定线程 | `--beam 2 --threads 4` settings.wav → “请打开设置。” |
| 模型加载耗时 | **111.13 ms**（5 次平均；另一次 127.10 ms） |
| 单次识别耗时（3 段） | wall **2.921 / 2.593 / 2.828 s**（×1.18 / ×0.92 / ×1.42 实时倍率；随机器负载波动） |
| 并发安全 | 两个 Win32 线程同时调用同一引擎识别 2 段语音，均得到正确文本 |
| 麦克风硬件路径 | 仅验证默认录音设备可打开及立即停止（0 采样）时给出清晰中文错误；**未进行真人说话录音与实时波形手工验收** |
| GUI 预览 | `docs/images/asr-ui.png`（1160×780，由 `--screenshot` 离屏 BMP 转 PNG） |

## 2. 复现命令

```powershell
cd D:\work\DSH\software\input\pinying
.\scripts\build_ucrt64.ps1 -Clean -RunTests           # 干净构建 + 12 个 CTest
ctest --test-dir build\ucrt64 --output-on-failure
.\build\ucrt64\asr_tests.exe                           # 155 项
python tests\test_asr_cli.py build\ucrt64\asr_cli.exe  # 52 项
.\build\ucrt64\asr_gui.exe --self-test build\ucrt64\asr_gui_selftest.log
Get-Content build\ucrt64\asr_gui_selftest.log
.\build\ucrt64\asr_bench.exe
.\build\ucrt64\asr_cli.exe --demo
.\build\ucrt64\asr_quickstart.exe
```

CMake 配置阶段会复制 6 个 WAV 到 `build/ucrt64/audio\`，复制 190 MB 模型到 `build/ucrt64/models/whisper\`。

## 3. CTest 与单元测试

最终干净构建 `ctest --test-dir build\ucrt64 --output-on-failure`：

```text
Test project D:/work/DSH/software/input/pinying/build/ucrt64
      Start  1: unit
 1/12 Test  #1: unit .............................   Passed    0.38 sec
      Start  2: cli_integration
 2/12 Test  #2: cli_integration ..................   Passed    0.70 sec
      Start  3: gui_selftest
 3/12 Test  #3: gui_selftest .....................   Passed    0.26 sec
      Start  4: t26_unit
 4/12 Test  #4: t26_unit .........................   Passed    1.51 sec
      Start  5: t26_cli_integration
 5/12 Test  #5: t26_cli_integration ..............   Passed    2.89 sec
      Start  6: t26_gui_selftest
 6/12 Test  #6: t26_gui_selftest .................   Passed    0.33 sec
      Start  7: hwr_unit
 7/12 Test  #7: hwr_unit .........................   Passed   21.17 sec
      Start  8: hwr_cli_integration
 8/12 Test  #8: hwr_cli_integration ..............   Passed   12.21 sec
      Start  9: hwr_gui_selftest
 9/12 Test  #9: hwr_gui_selftest .................   Passed    0.55 sec
      Start 10: asr_unit
10/12 Test #10: asr_unit .........................   Passed   22.60 sec
      Start 11: asr_cli_integration
11/12 Test #11: asr_cli_integration ..............   Passed   27.49 sec
      Start 12: asr_gui_selftest
12/12 Test #12: asr_gui_selftest .................   Passed   11.63 sec

100% tests passed out of 12

Total Test time (real) = 101.74 sec
```

`build\ucrt64\asr_tests.exe`（约 22–25 秒）：

| 测试组 | 结果 | 检查数 | 覆盖内容 |
|---|---|---:|---|
| `version_and_options` | PASS | 26 | 版本 1.0.0、错误文本、config/options 默认值、`asr_create_ex` 空指针/非法结构/负线程/缺失模型、自动与显式线程创建、销毁 NULL |
| `wav_decoding` | PASS | 32 | 内存合成 WAV：16 kHz 单声道逐样本、48 kHz 立体声混音并降到 16 kHz（4800→1600 点、常量 0.25）、8 kHz 升到 16 kHz、22.05 kHz→16 kHz、零帧 NO_AUDIO、8-bit 不支持、截断、缺 data、非 RIFF、非法参数 |
| `wav_files_and_assets` | PASS | 12 | 空路径/空输出/不存在文件错误码；`asr_demo.wav` 解码为 16 kHz 单声道、3.45±0.1 s、峰值在 (0.01,1.0]；释放清零 |
| `audio_assets` | PASS | 24 | 6 个示例 WAV 全部可加载、>1 s、16 kHz 单声道 |
| `recognition` | PASS | 27 | asr_demo / weather / offline 三段实际识别：文本逐字、片段数 ≥1、语言 id=1、音频时长、推理耗时 >0、重复释放安全 |
| `options_and_validation` | PASS | 26 | 参数/样本错误码顺序、INT_MAX+1、NaN/Inf、短音频、静音短路（空文本、lang=-1、infer=0）、非法 options、零初始化 options 等价默认、beam_size=2、空 initial_prompt（模型可能输出繁体，只要求非空文本） |
| `concurrent_recognition` | PASS | 8 | 两个 Win32 线程同时对同一引擎识别 asr_demo 与 weather：两个结果均逐字正确（内部 SRW 锁串行化） |
| **合计** | **全部 PASS** | **155** | 0 失败 |

单元测试输出：

```text
asr 1.0.0 — UCRT64 C11 unit tests (whisper.cpp + ggml-small-q5_1 backend)
version_and_options                        PASS (26 checks)
wav_decoding                               PASS (32 checks)
wav_files_and_assets                       PASS (12 checks)
audio_assets                               PASS (24 checks)
recognition                                PASS (27 checks)
options_and_validation                     PASS (26 checks)
concurrent_recognition                    PASS (8 checks)

155 checks, 0 failure(s)
```

测试过程中发现并修复的两个实现问题（保留说明以便复核）：

1. **静音短路重复释放**：静音路径把 `out->text` 指向堆字符串后未清空局部 `normalized` 指针，`done:` 清理再次 `free`，导致单元测试在 `asr_result_free` 崩溃（0xC0000374）。修复为所有权转移后置 `NULL`；静音测试与后续识别均通过。
2. **自动语言检测返回空文本**：whisper.cpp v1.9.6 中 `params.detect_language = true` 会在检测语言后立即返回；改为 `language = NULL`、`detect_language = false` 后自动检测继续转写，weather.wav 输出正确中文并报告 lang id=1。

## 4. 示例语音识别结果（默认配置）

默认配置：Whisper small q5_1，greedy（beam=0），`language=zh`，内置提示词“以下是普通话的语音输入。语音输入、手写输入、键盘输入、设置、打开应用。”，线程自动（本机 8）。

| 文件 | 时长 | 参考文本 | 实际识别结果 | 结论 |
|---|---:|---|---|---|
| `asr_demo.wav` | 3.46 s | 你好，欢迎使用语音输入。 | 你好，欢迎使用语音输入。 | 逐字一致 |
| `weather.wav` | 2.38 s | 今天天气很好。 | 今天天气很好。 | 逐字一致 |
| `offline.wav` | 4.03 s | 手写输入和语音输入都是离线的。 | 手写输入和语音输入都是离线的。 | 逐字一致 |
| `settings.wav` | 2.08 s | 请打开设置。 | 请打开设置。 | 逐字一致 |
| `china.wav` | 2.42 s | 中华人民共和国。 | 中华人民共和国。 | 逐字一致 |
| `meeting.wav` | 2.81 s | 明天上午九点开会。 | 明天上午9点开会。 | 语义一致；“九”写作“9” |

补充观察（开发期对照，非全部纳入自动化）：

- 同一 small q5_1 模型在未加入领域提示词/不同提示词下，“输入”可能被写成同音词“收入”（如“你好,欢迎使用语音收入。”）；加入当前内置提示后 6 段均未再出现该错误。tiny q5_1（32 MB）在同句上会写成“语音收入”，离线长句还有多处错字，因此默认选 small q5_1。
- `--prompt ""` 关闭内置提示后，weather.wav 被识别为“今天天氣很好”（繁体“氣”），说明内置提示对简体输出有实际影响；API 不强制改写模型输出。
- `--language auto` 对 weather.wav 先检测语言为 zh 再转写，结果正确，但本机单次约 6.87 s（比固定 zh 慢约一倍）。
- `--beam 2` 对 weather.wav 输出“今天天气很好。”；`--beam 2 --threads 4` 对 settings.wav 输出“请打开设置。”。
- 这些结果来自清晰的 SAPI 合成朗读语音；噪声、口音、口语化表达、远场麦克风未测试。

## 5. CLI 黑盒测试

`python tests\test_asr_cli.py build\ucrt64\asr_cli.exe`：**52 项检查，0 失败**（4 组全部 PASS）。

| 组 | 覆盖内容 |
|---|---|
| `test_version_and_help` | `--version` 为 `asr 1.0.0`；帮助含用法、`--file/--demo/--mic/--language/--beam`、whisper.cpp、MIT、OpenAI；无参数打印用法 |
| `test_file_recognition` | asr_demo.wav：路径/音频元数据（16000 Hz、1 声道、3.46 s）/语言 zh（id 1）/结果逐字/推理耗时 >0；weather.wav `--language auto` 结果逐字且语言 zh；meeting.wav → “明天上午9点开会。”；settings.wav `--beam 2 --threads 4` → “请打开设置。” |
| `test_demo` | 退出码 0；标题/后端说明；4 段文件、参考文本与识别结果均出现；结尾“演示结束：4 段中 4 段与参考文本逐字一致” |
| `test_invalid_inputs` | 缺失 WAV、伪造内容文件 → 退出码 2 且提示“无法读取音频文件”；`--model` 指向不存在文件、`ASR_WHISPER_MODEL` 指向不存在文件 → 退出码 2 且“无法创建引擎”/whisper.cpp；未知选项、`--beam 9`、`--beam -1`、`--threads -2`、`--limit 3`、缺参数、`--demo --mic` 同时使用 → 退出码 2 |

CLI 输出示例（asr_demo.wav，最终干净构建）：

```text
== asr 1.0.0 离线语音转文字 ==
识别对象：audio/asr_demo.wav
原始音频：16000 Hz，1 声道；识别输入：3.46 s（16 kHz 单声道）
语言：zh（whisper 语言编号 1）
识别结果：你好，欢迎使用语音输入。
推理耗时：3.03 s
```

（推理耗时随运行波动；最终 CLI 测试中约 2.5–3.5 s；`--language auto` 约 6–7 s。）

## 6. GUI 自测

`build\ucrt64\asr_gui.exe --self-test build\ucrt64\asr_gui_selftest.log`（隐藏窗口；通过真实 `WM_LBUTTONDOWN/WM_LBUTTONUP` 点击按钮，由按钮处理函数加载示例 WAV、运行 whisper.cpp、更新界面）：**20 项检查全部 PASS**。

```text
asr GUI self-test (button messages + sample WAV -> whisper.cpp -> result -> EDIT)
PASS input box is a native EDIT control
PASS EDIT control is a child of the main window
PASS starts idle with no result or recording
PASS sample button loads audio/asr_demo.wav samples
PASS asr_demo.wav is recognized as 你好，欢迎使用语音输入。
PASS result reports audio duration (~3.45 s) and inference time
PASS language is detected as Chinese (zh) with at least one segment
PASS recognizing a sample does not write into EDIT before commit
PASS commit button appends recognized text into EDIT
PASS commit keeps the recognition result on screen
PASS second sample (weather.wav) is recognized as 今天天气很好。
PASS second commit appends after the previous text in EDIT
PASS recognize button re-runs the current audio with the same result
PASS re-recognizing does not modify EDIT
PASS clear-text button empties EDIT
PASS clear-text keeps the recognition result and audio
PASS third sample (offline.wav) is recognized as 手写输入和语音输入都是离线的。
PASS result can be committed again after clearing text
PASS EDIT accepts direct text input
PASS direct EDIT input leaves recognition state intact

SUMMARY checks=20 failures=0
```

预览图 `docs/images/asr-ui.png` 由 `asr_gui.exe --screenshot docs\images\asr-ui.bmp` 在隐藏窗口真实识别 `audio/asr_demo.wav` 并上屏后离屏渲染（1160×780），再以 Pillow 转 PNG。已人工目视确认布局正常：麦克风按钮、波形、识别结果“你好，欢迎使用语音输入。”、音频/推理/语言元信息与“已上屏文本”输入框内容均正确显示。

**未验证**：系统级真实鼠标点击、真实麦克风说话录音、扬声器播放、实时电平动画的长时间观察、高 DPI 多屏、麦克风权限被拒时的 GUI 错误文案显示（`asr_mic_start` 错误分支逻辑存在，但 GUI 该分支未通过自动化注入）。

**麦克风路径探测**：`echo. | asr_cli.exe --mic`（立即停止，约 0.4 s）→ 程序成功打开默认录音设备、停止后得到 0 个采样，输出“没有录到声音：请检查麦克风权限或录音设备后重试”，退出码 2，无崩溃/泄漏迹象。该探测不包含任何实际语音录制。

## 7. 基准（最终干净构建）

`build\ucrt64\asr_bench.exe`：

```text
asr 1.0.0 benchmark — whisper.cpp + ggml-small-q5_1 on CPU (wall-clock, varies by machine)
create engine (load whisper.cpp model) + destroy: 111.13 ms average over 5 runs
audio/asr_demo.wav                 audio   3.46 s   wall  2.921 s   inference  2.921 s   speed x 1.18 realtime
                                   result: 你好，欢迎使用语音输入。
audio/weather.wav                  audio   2.38 s   wall  2.593 s   inference  2.593 s   speed x 0.92 realtime
                                   result: 今天天气很好。
audio/offline.wav                  audio   4.03 s   wall  2.828 s   inference  2.828 s   speed x 1.42 realtime
                                   result: 手写输入和语音输入都是离线的。
```

另一次运行（同逻辑）：创建 127.10 ms；三段 wall 3.129 / 2.604 / 2.888 s（×1.10 / ×0.91 / ×1.40）。可见 2–4 秒短语音的本机整段推理约 2.6–3.1 秒，接近或略慢于实时，不适合要求低延迟的流式字幕；作为“说完一句后上屏”的离线语音输入可用。CPU 为 AMD Ryzen 7 5800H（16 逻辑处理器，whisper 默认使用 8 线程），`-static` 链接对推理耗时无明显影响。

## 8. 构建与数据完整性

- 干净构建：90 个 Ninja 步骤；GCC 编译告警 0；CMake 配置阶段第三方 whisper.cpp 产生 2 条 CMake 提示（`cmake_minimum_required` 弃用提示与 Git 缺失），非本项目代码问题。
- 可执行文件依赖：`objdump -p asr_cli.exe` 仅显示 Windows 系统 DLL（KERNEL32、ADVAPI32、WINMM 与 UCRT api-ms-win-crt-*），无 libstdc++/libgcc/winpthread 动态依赖。
- 模型：190,085,487 字节，SHA-256 `ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb`（与 `models/whisper/SHA256SUMS` 一致）。
- 上游 **tiny q5_1** 对照模型（32,152,673 字节，SHA-256 `818710568da3ca15689e31a743197b520007872ff9576237bda97bd1b469c3d7`）仅用于开发期对比，**未随仓库分发**。
- whisper.cpp 源码归档：`v1.9.6` tarball 10,064,959 字节，SHA-256 `7ab15dc88022d2425ad94dcffd8abbf1b6d7018089b4e48d6b40780738e0b445`；`third_party/whisper.cpp/src/whisper.cpp` SHA-256 `11a5b65894485c357239d5cdc4bbb407782fadfc9bf23f85927bf8a082957d71`。
- 示例 WAV：6 段共约 530 KB，由 `tools/generate_asr_audio.ps1` 可重现生成；详见 `audio/README.md`。

## 9. 已知问题、限制与未验证项

1. **未做真人麦克风语音测试**：全部识别准确率数据来自 SAPI 合成朗读；实际麦克风信噪比、口音、口语、远场、多人环境未验证。麦克风代码只验证了打开/立即停止错误路径。
2. 模型为通用 Whisper small q5_1，存在同音字/数字写法差异/繁体输出（关闭提示时）；专有名词和生僻词可能出错。
3. 非流式、单线程 UI 同步等待 2–4 秒；长语音更慢；GUI 结果面板显示空间有限（完整文本可上屏到 EDIT 查看）。
4. WAV 仅 16-bit PCM，线性重采样无抗混叠滤波；高采样率下对高频有衰减/混叠，语音识别通常仍可用，但非高保真音频工具。
5. 静音阈值简单；非常轻的声音可能被判静音；背景噪声较大时不会自动过滤，可能产生空结果或误识。
6. 麦克风辅助仅 Windows WinMM，固定默认设备 16 kHz 单声道；非 Windows 为桩实现，未测试。
7. 单段最长 60 秒（API 允许最多 300 秒）；内存占用较高（模型 + whisper 工作缓冲），未在多实例并发 load 下评估内存峰值。
8. 模型与 whisper.cpp 的许可证/声明必须随分发保留。

## 10. 结论

按用户要求新增了基于开源库的离线语音输入引擎 asr 1.0：以 whisper.cpp v1.9.6 为识别库、Whisper small q5_1 为模型，提供 C API、CLI（文件/麦克风/演示）、原生 Win32 语音输入界面（麦克风录音、示例语音、识别结果上屏）、WAV/麦克风输入适配与完整文档/许可声明。干净构建 90 步、GCC 零告警；CTest 12/12 通过（asr 单元 155 项、CLI 52 项、GUI 20 项全部通过）；6 段 SAPI 合成示例语音 5 段逐字一致、1 段数字写法差异；本机每段 2–4 秒语音整段识别约 2.6–3.1 秒。真实麦克风环境下的准确率与体验仍需用户在实际设备上进一步确认。
