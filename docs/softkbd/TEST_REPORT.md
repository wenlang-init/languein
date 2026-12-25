# softkbd / tts 测试报告（虚拟软键盘 + SAPI 文字转语音）

- 日期：2026-12-25（Asia/Shanghai）
- 版本：softkbd 1.0.0、tts 1.0.0
- 平台：Windows x64（UCRT64 GCC/G++ 16.2.0，CMake 4.4.5、Ninja 1.13.2、CTest 4.4.5）
- TTS 后端：Windows SAPI 5（本机选中语音 `Microsoft Huihui Desktop - Chinese (Simplified)`）
- 关联资产：hwr 的 PP-OCRv6 small + ONNX Runtime 1.31.1；asr 的 whisper.cpp v1.9.6 + Whisper small q5_1；pinyin9/t26 内嵌词库

## 1. 结论摘要

| 验证项 | 结果 |
|---|---|
| 干净目录 UCRT64 Release 构建全部目标（含 softkbd、tts） | 成功，**97 个 Ninja 构建步骤**，**GCC 编译告警 0**（配置阶段仍只有 2 条第三方 whisper.cpp 的 CMake 提示） |
| CTest 全部测试 | **14/14 通过**，总耗时 **152.47 s**（含原有 9 个 + asr 3 个 + tts_unit + softkbd_gui_selftest） |
| `tts_tests.exe`（CTest `tts_unit`） | **92 项检查，0 失败**（3.23 s） |
| `softkbd.exe --self-test`（CTest `softkbd_gui_selftest`） | **47 项检查，0 失败**（7.32 s） |
| softkbd 自测覆盖面 | 共享多行 EDIT；T9 9466→中/中国、64427→你好（补齐/纠错/预测）；T26 zg→中国、xi'an→西安；手写鼠标轨迹写“中”、示例中/国、撤销/清空/重新识别；语音示例识别 asr_demo.wav 并上屏/重新识别；SAPI 选中文语音、导出 WAV、朗读按钮异步开始/停止、空文本不朗读、清空文本、直接编辑 |
| 四模式预览 | 4 张 1200×880 PNG：`softkbd-ui.png`（T9）、`softkbd-t26.png`、`softkbd-hwr.png`、`softkbd-asr.png`，由 `--screenshot ... --mode ...` 离屏渲染并目视检查 |
| TTS WAV 导出 | `你好，欢迎使用语音输入。` → 110,606 字节，16 kHz/单声道/16-bit PCM，3.46 s，峰值幅度 28023 |
| TTS 异步朗读状态 | 临时音量 0 下点击“朗读文本”：SAPI 最终报告 speaking=1；点击“停止朗读”后回 0；空文本不启动 |
| softkbd 运行时依赖 | 仅 Windows 系统 DLL（ADVAPI32/GDI32/KERNEL32/OLE32/SHELL32/USER32/WINMM + UCRT），无 libstdc++/libgcc/winpthread 动态依赖 |

各测试耗时（本次完整 CTest）：unit 0.46、cli 0.90、gui 0.29、t26_unit 1.57、t26_cli 3.27、t26_gui 0.44、hwr_unit 23.47、hwr_cli 13.50、hwr_gui 0.58、asr_unit 37.23、asr_cli 42.31、asr_gui 17.86、tts_unit 3.23、softkbd_gui_selftest 7.32 秒。本次完整运行中 asr 三项较单独运行（22.60/27.49/11.63 s）明显偏慢，总耗时由 101.74 s 增至 152.47 s，属于机器负载/调度波动；各测试均远低于超时限制。

## 2. 复现命令

```powershell
cd D:\work\DSH\software\input\pinying
.\scripts\build_ucrt64.ps1 -Clean -RunTests
ctest --test-dir build\ucrt64 --output-on-failure
.\build\ucrt64\tts_tests.exe
.\build\ucrt64\softkbd.exe --self-test build\ucrt64\softkbd_selftest.log
Get-Content build\ucrt64\softkbd_selftest.log
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-ui.bmp --mode t9
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-t26.bmp --mode t26
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-hwr.bmp --mode hwr
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-asr.bmp --mode asr
# 手工体验（未自动化）：.\build\ucrt64\softkbd.exe
```

## 3. TTS 单元测试（92 项检查）

最终干净构建输出：

```text
tts 1.0.0 — Windows SAPI 5 text-to-speech unit tests
version_and_config                         PASS (23 checks)
  selected voice: Microsoft Huihui Desktop - Chinese (Simplified)
voice_and_controls                         PASS (28 checks)
arguments_and_errors                       PASS (14 checks)
  synthesized WAV: 110606 bytes, 3.46 s, peak amplitude 28023
save_wav                                   PASS (17 checks)
async_speak_and_stop                       PASS (10 checks)

92 checks, 0 failure(s)
```

覆盖内容：

- `version_and_config`（23）：版本 1.0.0、错误文本、`tts_config_init` 默认值、非法 struct_size / rate ±11 / volume -1、101、NULL 输出、默认配置与零初始化配置创建、销毁 NULL、未知语音名返回 `TTS_ERR_VOICE_NOT_FOUND`。
- `voice_and_controls`（28）：默认选中中文语音（`Microsoft Huihui Desktop - Chinese (Simplified)`）；`tts_get_info` 空指针错误、初始 rate 0/volume 100/speaking 0；`tts_set_rate` 边界 -10..10、越界错误、NULL 引擎错误；`tts_set_volume` 0..100、越界错误；显式 `voice_name="Huihui"`、rate=3、volume=70 创建并验证。
- `arguments_and_errors`（14）：`tts_speak` 的 NULL 引擎/NULL 文本/空文本/未知 flag/非法 UTF-8；`tts_stop(NULL)`；`tts_is_speaking(NULL)`；`tts_save_wav` 的 NULL/空文本/空路径；写入不存在目录返回 `TTS_ERR_IO` 且引擎仍可用（speaking 0）。
- `save_wav`（17）：`tts_save_wav("你好，欢迎使用语音输入。", "tts_unit_test.wav")` 返回 OK；解析 RIFF/WAVE，fmt=PCM、1 声道、16000 Hz、16-bit，data 区约 3.46 s 且 PCM 峰值幅度 28,023（非静音）；再次保存“今天天气很好。”覆盖同一路径成功；清理文件。生成文件 110,606 字节，与之前用 System.Speech 生成的同文本 SAPI WAV 长度一致。
- `async_speak_and_stop`（10）：音量设为 0（静音，避免测试发出声音）后 `tts_speak(..., TTS_SPEAK_ASYNC)` 成功；轮询最多约 4 秒观察到 `tts_is_speaking()==1`（SAPI 有约 0.6 秒起播延迟，开发探针测得约 640 ms 开始进入 speaking 状态）；`tts_stop` 后回到 0，重复 stop 成功；静音下同步 `tts_speak("你好。", 0)` 返回成功且随后不再 speaking；恢复音量 100。

**未验证**：真人听感（是否清晰自然、多音字/数字读法是否合适）、真实扬声器音量大小、不同 Windows 版本/无中文语音系统。测试只验证 SAPI 状态、WAV 内容与 API 行为；开发阶段探针曾在未静音的情况下调用异步 SAPI 朗读并调用停止，状态机符合预期，但未作主观听音评价。

## 4. softkbd GUI 自测（47 项检查）

最终干净构建 `softkbd.exe --self-test build\ucrt64\softkbd_selftest.log`（隐藏窗口，真实按钮点击/键盘消息由窗口过程分发；手写使用 `WM_LBUTTONDOWN/WM_MOUSEMOVE/WM_LBUTTONUP` 沿模板轨迹；不访问麦克风；TTS 朗读时临时静音）：

```text
softkbd self-test (button messages across T9 / T26 / handwriting / voice / SAPI speech)
PASS shared input box is a native EDIT control
PASS EDIT control is a child of the main window
PASS shared EDIT is multiline
PASS all four input engines are initialized
PASS SAPI text-to-speech engine is initialized
PASS window starts in T9 mode
PASS T9 keypad clicks 9-4-6-6 build code 9466
PASS T9 9466 leads with 中 (completion candidate 中国 present)
PASS T9 9466 second candidate is 中国
PASS clicking T9 candidate 中 appends it to the shared EDIT
PASS T9 commit clears code and refreshes prediction candidates
PASS T9 keypad clicks 6-4-4-2-7 build code 64427
PASS T9 64427 fuzzy-correction path leads with 你好
PASS T9 commit-first button appends 你好 after the previous candidate text
PASS T9 commit-first clears code
PASS clicking the 26-key tab switches to T26 mode
PASS QWERTY z then g builds code zg
PASS T26 abbreviation zg offers 中国
PASS clicking T26 candidate 中国 appends it and clears code
PASS QWERTY with apostrophe builds xi'an
PASS T26 syllable boundary xi'an offers 西安
PASS clicking T26 candidate 西安 appends it and clears code
PASS clicking the handwriting tab switches to HWR mode
PASS mouse drawing via WM_LBUTTONDOWN/MOUSEMOVE/LBUTTONUP records 4 strokes for 中
PASS handwriting 中 leads with candidate 中
PASS clicking handwriting candidate appends 中 and clears the pad
PASS handwriting sample button loads 中 template (4 strokes) and recognizes it
PASS handwriting undo removes one stroke and re-recognizes
PASS handwriting clear empties the pad and candidates
PASS second handwriting sample loads 国 (8 strokes) and recognizes it
PASS handwriting recognize-again button keeps 国 as top candidate
PASS clicking the voice tab switches to ASR mode (idle, no result)
PASS voice sample button recognizes asr_demo.wav as 你好，欢迎使用语音输入。
PASS voice result reports ~3.45 s audio, positive inference time, language zh
PASS voice commit button appends recognized text into the shared EDIT
PASS voice recognize-again button reruns recognition on the current audio
PASS voice recognize-again does not modify the shared EDIT
PASS TTS selects an installed Chinese SAPI voice
PASS TTS synthesizes text to WAV without playing it
PASS TTS WAV export is a non-trivial RIFF/WAVE file
PASS read-text button starts asynchronous SAPI speech (test muted)
PASS SAPI reports speaking state after clicking read-text
PASS status shows active reading while speech plays
PASS stop-reading button stops speech and clears active state
PASS clear-text button empties the shared EDIT
PASS read-text with an empty EDIT does not start speech
PASS shared EDIT accepts direct text input

SUMMARY checks=47 failures=0
```

关键结论：

- **九宫格**：按 9-4-6-6 得到候选首位“中”、第二“中国”；点击“中”后共享 EDIT 变为“中”，编码清空且刷新为预测候选；再按 6-4-4-2-7 经纠错得到首选“你好”，点“上屏首选”后 EDIT 为“中你好”。
- **26 键**：点击 z、g → 编码 `zg`，候选含“中国”；点击该候选后 EDIT 追加“中国”并清空编码；点击 x、i、'、a、n → 编码 `xi'an`，候选含“西安”，点击后追加“西安”。
- **手写**：模拟鼠标写“中”记录 4 笔并首选“中”；点候选中上屏后画布清空；示例笔迹载入“中”（4 笔）→撤销变 3 笔并重新识别→清空→再次示例载入“国”（8 笔）首选“国”→“重新识别”保持候选。
- **语音**：切换语音页后空闲；点“示例语音”识别 asr_demo.wav 得“你好，欢迎使用语音输入。”，音频约 3.45 s、推理时间 >0、语言 zh；“上屏到输入框”把文本追加到共享 EDIT；“重新识别”结果一致且不改 EDIT。
- **朗读**：初始化后选中中文语音；`tts_save_wav` 导出非平凡 WAV（>40000 字节，RIFF/WAVE）；静音下点“朗读文本”后 SAPI 报告 speaking=1，界面处于活动朗读状态；“停止朗读”后 speaking=0 且活动状态清零；清空文本后 EDIT 为空；文本为空时点“朗读文本”不启动；EDIT 可直接输入文字。
- 自测耗时：独立运行为 7.7 s，CTest 记录 7.32 s（远低于 wrapper 30 s 超时）。

**未验证**：系统级真实鼠标/键盘人工操作、真实麦克风录音、TTS 扬声器实际出声的主观听感、高 DPI 多屏、长时间连续使用、窗口切换/最小化后的重绘细节。

## 5. 预览与视觉检查

四张截图均由同一 `softkbd.exe --screenshot <bmp> --mode <t9|t26|hwr|asr>` 在隐藏窗口实际运行对应引擎（T26 查询、手写模型识别、Whisper 语音识别、SAPI 可用性检查）后离屏渲染为 24 位 BMP，再经 Pillow 转 PNG（1200×880）：

| 图片 | 模式 | 渲染状态 |
|---|---|---|
| `docs/images/softkbd-ui.png` | 九宫格 T9 | EDIT “你好，欢迎使用语音输入。”；编码 9466，8 个候选（中/中国/种/重/众/重要/中心/重大），类型标签“补齐”；完整数字键区 |
| `docs/images/softkbd-t26.png` | 26 键全键盘 | EDIT “中国”；编码 zg，候选 中国/这个/最高/整个/职工/祖国/资格/中共，标签“精确”；完整 QWERTY 键盘与示例提示 |
| `docs/images/softkbd-hwr.png` | 手写输入 | EDIT “手写与语音，让输入更自然。”；画布显示模板“中”的 4 笔；候选 中（置信度 100.0%，完整）/申/史…（部分） |
| `docs/images/softkbd-asr.png` | 语音输入 | EDIT 与结果面板均为“你好，欢迎使用语音输入。”；元信息 音频 3.46 s、语言 zh、1 片段；波形与麦克风按钮 |

四张 PNG 均已用图像查看工具目视检查布局。预览过程中发现并修复一个问题：候选类型标签最初用窄字符 `snprintf("%ls")` 写入按 UTF-8 存储的 `tag`，在当前 C locale 下中文类型标签渲染为空；改为显式 `WideCharToMultiByte` 转 UTF-8 后，九宫格与 26 键候选行正确显示“补齐/精确”等标签，并重新生成全部预览图。

## 6. 构建与依赖

- CMake 配置阶段：`enable_language(CXX)` 用于 whisper.cpp；`third_party/whisper.cpp` 静态构建（约 35 个目标）。`tts` 链接 `ole32 oleaut32`；`softkbd` 链接 `pinyin9 t26 hwr asr tts user32 gdi32 comctl32 shell32 winmm ole32 oleaut32`，通过 `asr_prepare_executable` 以 C++ 链接器加 `-static` 静态嵌合 C++ 运行时。
- 干净构建 97 步（配置 5.8 s + 构建 37.0 s，16 并行），GCC 告警 0。
- `objdump -p softkbd.exe`：仅系统 DLL（ADVAPI32/GDI32/KERNEL32/OLE32/SHELL32/USER32/WINMM 与 UCRT api-ms-win-crt-*）。
- 运行时必须提供：`onnxruntime.dll`、`onnxruntime_providers_shared.dll`、`models/ppocrv6/{ppocrv6_small_rec.onnx,dict_v6.txt}`、`models/whisper/ggml-small-q5_1.bin`，以及示例语音 `audio/asr_demo.wav` 等。系统需安装 SAPI 中文语音才能按要求用中文朗读；本机已安装 Microsoft Huihui Desktop。
- 测试日志：`build/softkbd-final-build.log`、`build/softkbd-final-test.log`、`build/softkbd-final-selftest.log`、`build/tts-final-unit.log`（均为最终干净构建产物）。

## 7. 已知限制与未验证项

1. softkbd 是**自带文本输入区的独立虚拟键盘窗口**，不是全局键鼠注入/输入法框架（TSF）实现；不向其它前台应用发送字符。
2. TTS 使用 Windows SAPI 5 系统语音，不是开源跨平台合成库；中文语音是否可用取决于系统安装。未测试无语音/多语音/非中文系统下的回退效果（代码：无中文则选第一个可用语音；无语音则 softkbd 朗读按钮禁用）。
3. 语音识别是同步整段推理（界面阻塞约 2–4 秒），与 asr 引擎相同；手写单字、离线语音模型边界均继承自各引擎。当前未接真实麦克风做人工说话验收；自测不访问麦克风。
4. TTS 未提供语速/音量/语音选择的界面控件，也未提供朗读进度或导出按钮；这些只在 `tts` API 中支持。
5. 朗读听感、真实麦克风效果、真实鼠标键盘手工操作未验证；仅验证消息驱动的 GUI 自测、SAPI 状态/ WAV 文件、预览图目视检查。
6. 许可：softkbd 与 tts 为项目原创代码（MIT）；SAPI 是 Windows 系统组件不随项目分发；hwr/asr 的第三方模型与库声明继续有效（见根目录 `THIRD_PARTY_NOTICES.md`）。

## 8. 结论

虚拟软键盘窗口 softkbd 1.0 已实现并集成九宫格、26 键、手写、语音四种既有输入方式及新增的 SAPI 文字转语音朗读/停止/WAV 导出能力。干净构建 97 步、GCC 编译零告警；CTest 14/14 通过（152.47 s）；tts 92 项检查、softkbd 47 项交互自测全部通过；四模式预览图正常。真实键鼠、真实麦克风录音及扬声器听感仍需用户在实际桌面环境中体验确认。
