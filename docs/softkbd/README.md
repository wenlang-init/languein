# softkbd — 虚拟软键盘输入窗口（四种输入方式 + 文字转语音朗读）

版本：1.0.0（2026-12-25）　平台：Windows x64（UCRT64 构建）

## 1. 概述

`softkbd.exe` 是本项目的统一虚拟软键盘窗口。它把之前实现的四种输入方式收进同一个窗口，共用一个可编辑的文本输入区，并新增**文字转语音（TTS）朗读**输出：

| 功能 | 后端 | 说明 |
|---|---|---|
| 九宫格 T9 | pinyin9 1.0 | 数字键 2–9，一键多字母，补齐 / 纠错 / 预测 / 用户学习 |
| 26 键全键盘 | t26 1.0 | 全拼、简拼、混拼、音节边界 `'`、补齐、纠错、预测与学习 |
| 手写输入 | hwr 2.0（PP-OCRv6 small + ONNX Runtime） | 鼠标/触控笔画布，逐笔书写抬笔即识别，不要求笔顺 |
| 语音输入 | asr 1.0（whisper.cpp + Whisper small q5_1） | 麦克风录音或内置示例 WAV，离线语音转文字 |
| 文字转语音朗读 | tts 1.0（Windows SAPI 5 系统语音） | 将文本输入区的内容朗读出来；支持停止、导出 WAV |

所有识别、合成都在本机离线完成（SAPI 使用系统已安装的语音，不联网）；不包含任何自研识别/合成模型。

![softkbd 虚拟软键盘（九宫格模式）](../images/softkbd-ui.png)

其它模式预览（同一窗口切换模式的状态）：

| 26 键全键盘 | 手写输入 |
|---|---|
| ![26 键模式](../images/softkbd-t26.png) | ![手写模式](../images/softkbd-hwr.png) |
| **语音输入** |  |
| ![语音模式](../images/softkbd-asr.png) |  |

> 四张预览图均位于 `docs/images/`（1200×880）：`softkbd-ui.png`（九宫格）、`softkbd-t26.png`、`softkbd-hwr.png`、`softkbd-asr.png`。

## 2. 窗口布局

- **顶部标题栏**：徽标 + 标题“softkbd · 虚拟软键盘” + 离线功能说明；右侧三个按钮：
  - `清空文本`：清空共享文本输入区（若正在朗读先停止；各输入法的编码/手写笔画/语音结果保留）。
  - `朗读文本`：把文本输入区当前内容交给 SAPI 异步朗读。文本为空时不启动朗读并提示。
  - `停止朗读`：立即停止当前朗读并清空播放队列（朗读中按钮变红）。
- **文本输入区**：顶部原生多行 EDIT，四种输入方式的候选/结果都上屏到这里，也可以直接用键盘编辑。它是全部输入方式的唯一输出汇点；TTS 朗读的也是这里的文本。
- **模式标签**：`九宫格 T9` / `26 键全键盘` / `手写输入` / `语音输入`，点击切换。标签右侧显示 TTS 状态：`朗读就绪 · <语音名>` 或 `● 正在朗读… · <语音名>`。
- **主面板**：随当前模式显示对应键盘/画布/语音面板。
- **底部状态栏**：左侧显示最近一次操作结果/错误；右侧显示引擎说明。

窗口逻辑尺寸 1200×880，在 120–200% DPI 下自绘内容整体缩放，原生 EDIT 按系统 DPI 缩放。

## 3. 各模式操作

### 3.1 九宫格 T9

- 右侧 3×4 键区：`1 2 3 / 4 5 6 / 7 8 9 / 退格 0 上屏`；`2–9` 输入数字，`1/0` 插入分段显示分隔符 `'`（不改变匹配），`退格` 删编码末位，`上屏` 提交首选。
- 左侧编码面板显示当前数字串与候选数；下方 8 行候选显示序号、候选词、拼音与类型标签（`精确` / `补齐` / `纠错` / `预测`）。
- 点击候选行上屏该候选；底部 `上屏首选`、`清空编码`、`重置上下文`。
- 上屏调用 `pinyin9_commit` 更新上下文与用户学习；编码清空后候选自动变为下一词预测。支持补齐（`9466 → 中/中国`）、纠错（`64427 → 你好`）、上下文预测（上屏“你好”后空输入/继续输入给出预测）。编码最多 64 位数字。

### 3.2 26 键全键盘

- 右侧 QWERTY 三行字母键（`q w e r t y u i o p` / `a s d f g h j k l` / `z x c v b n m '`），第四行 `退格` 与 `上屏首选`；`'` 键用于音节边界（如 `xi'an → 西安`）。
- 左侧编码面板显示字母串与候选数；8 行候选显示候选、拼音、类型标签。点击候选或 `上屏首选` / 退格 / 清空编码 / 重置上下文。
- 支持全拼（`zhongguo`）、简拼（`zg → 中国`）、混拼（`zhongg → 中国`）、前缀补齐（`zhonggu`）、纠错（`zhonhguo`）与预测；上屏后编码清空并刷新为下一词预测。编码最多 64 个字母。

### 3.3 手写输入

- 左侧画布（572×448 逻辑像素，十字虚线引导）：按住鼠标/触控笔逐笔书写，每次抬笔（`WM_LBUTTONUP`）自动调用 `hwr_recognize`，显示“已写 N 笔 · 识别 X ms”。
- 右侧 8 行候选：序号、汉字、置信度 `%`、完整/部分/无模板标签；点击候选上屏并清空画布。
- 按钮：`撤销一笔`（移除最后一笔后重新识别）、`清空手写`、`重新识别`、`示例笔迹`（在中 / 国 / 你 / 好模板间循环，不需要麦克风或手写板即可演示）。最多 24 笔、每笔最多 512 点。
- 后端与 hwr 2.0 相同：PP-OCRv6 small + ONNX Runtime；不要求标准笔顺。

### 3.4 语音输入

- 大麦克风按钮 / `开始录音`：用默认输入设备录 16 kHz 单声道 PCM（最长 60 秒，超时自动停止并识别）；再次点击麦克风 / `停止并识别` / 按 Enter 停止并识别；录音中 Esc 取消。50 ms 定时器刷新波形电平。
- `示例语音`：依次加载 `audio/asr_demo.wav`、`weather.wav`、`offline.wav` 并识别；`重新识别` 对当前音频再推理。
- 右侧结果面板显示识别文本；下方元信息“音频 X s · 推理 Y s · 语言 zh · N 片段”；`上屏到输入框` 把结果追加到顶部共享 EDIT（可多次追加）。
- 后端与 asr 1.0 相同：whisper.cpp v1.9.6 + Whisper small q5_1，单线程内串行化。识别在界面线程同步执行，点击停止后界面显示“正在识别，请稍候…”并阻塞约 2–4 秒（本机），随后显示结果。
- 无麦克风/权限被拒：单段录音或示例语音仍可使用；开始录音失败时底部状态栏显示中文错误原因。

### 3.5 朗读（TTS）

- `朗读文本`：读取共享 EDIT 当前文本，调用 `tts_speak(engine, utf8, TTS_SPEAK_ASYNC)`，SAPI 在后台朗读；状态栏/标签右侧显示正在朗读；朗读结束后状态自动变为“朗读就绪”。
- `停止朗读`：调用 `tts_stop` 清空队列并停止；`清空文本` 在朗读中也会先停止。
- 默认自动选择已安装的简体中文 SAPI 语音（本机为 `Microsoft Huihui Desktop - Chinese (Simplified)`）；若系统没有中文语音则选择第一个可用语音（可能在中文文本上表现不佳）。
- 通过底层 `tts` 库还支持设置语速（-10..10）、音量（0..100）、显式选择语音（`voice_name` 子串）与把文本导出为 16 kHz 单声道 16-bit PCM WAV（`tts_save_wav`）；本窗口的朗读按钮使用默认语速 0、音量 100，暂未提供语音/语速/音量选择控件。
- 详细 API 与实现见 [TTS.md](TTS.md)。

## 4. 运行

```powershell
# 正常启动（窗口模式）
.\build\ucrt64\softkbd.exe

# 自动交互回归（隐藏窗口；测试 SAPI 朗读时临时静音，不访问麦克风）
.\build\ucrt64\softkbd.exe --self-test build\ucrt64\softkbd_selftest.log
Get-Content build\ucrt64\softkbd_selftest.log

# 离屏渲染预览（--mode 可选 t9（默认）/ t26 / hwr / asr）
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-ui.bmp --mode t9
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-t26.bmp --mode t26
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-hwr.bmp --mode hwr
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-asr.bmp --mode asr
```

（`--screenshot` 写出 24 位 BMP，不截取桌面；文档中的 PNG 由这些 BMP 用 Pillow 转存。`--mode` 仅用于截图/展示，正常启动默认进入九宫格模式；也可用于自动化截取不同标签页状态。）

## 5. 运行时文件与分发

`softkbd.exe` 静态链接了 pinyin9/t26/hwr(C)/asr/tts 与 whisper.cpp/ggml C++ 运行时；但以下**外部运行时资产**仍必须随程序提供：

```text
softkbd.exe
onnxruntime.dll                         （hwr 手写后端）
onnxruntime_providers_shared.dll        （同上）
models\ppocrv6\ppocrv6_small_rec.onnx    （hwr 模型）
models\ppocrv6\dict_v6.txt              （hwr 字典）
models\whisper\ggml-small-q5_1.bin       （asr 语音模型，约 181 MB）
audio\asr_demo.wav、weather.wav、offline.wav（“示例语音”使用；建议连同全部 audio 分发）
```

查找规则：模型/DLL 由各引擎按自己的顺序在 exe 目录、当前目录、源码树布局查找（同 hwr/asr 文档）；`audio` 由窗口按 exe 目录 `audio\` → 上级/上两级 `audio\` → 当前目录 `audio\` → 编译期源码目录查找。CMake 配置阶段均已复制到 `build\ucrt64\`。

朗读使用 Windows 系统自带的 SAPI 5 语音（本机 `Microsoft Huihui Desktop`，zh-CN）；不随项目分发语音包，也不需要额外 DLL。若目标系统没有可用 SAPI 语音，窗口仍可正常使用输入功能，但朗读按钮禁用/提示不可用；需要在“设置 → 时间和语言 → 语音”安装中文语音。

环境变量 `HWR_ORT_DLL`、`HWR_PPOCR_MODEL`、`HWR_PPOCR_DICT`、`ASR_WHISPER_MODEL` 对相应引擎仍然有效。

## 6. 源码结构

| 文件 | 作用 |
|---|---|
| [examples/softkbd.c](../../examples/softkbd.c) | 统一窗口：布局、四模式绘制与交互、TTS 控件、自测、离屏预览 |
| [include/tts.h](../../include/tts.h) / [src/tts.c](../../src/tts.c) / [src/tts_utils.c](../../src/tts_utils.c) | TTS 公开 API 与 Windows SAPI 5 COM（ISpVoice / ISpStream）实现 |
| [tests/test_tts.c](../../tests/test_tts.c) | TTS 单元测试（92 项检查，CTest `tts_unit`） |
| [docs/softkbd/TTS.md](TTS.md) | TTS 设计、API、语音选择、WAV 导出与限制 |
| [docs/softkbd/TEST_REPORT.md](TEST_REPORT.md) | 统一窗口与 TTS 的测试记录、截图与边界 |

CMake 目标：`softkbd`（WIN32 GUI）、`tts`、`tts_tests`；CTest 新增 `tts_unit` 与 `softkbd_gui_selftest`。`softkbd` 与 asr 一样使用 C++ 链接器和 `-static`，运行时只依赖 Windows 系统 DLL（USER32/GDI32/SHELL32/WINMM/OLE32/ADVAPI32/KERNEL32 与 UCRT）。

## 7. 测试与验证概要

最终干净构建（2026-12-25）：**97 个 Ninja 构建步骤，GCC 编译告警 0**；CTest **14/14 通过**（总耗时 **152.47 s**，并行/机器负载会影响耗时）。其中：

- `tts_unit`：**92 项检查**全部通过（约 3.23 s）。
- `softkbd_gui_selftest`：**47 项检查**全部通过（约 7.32 s），覆盖九宫格、26 键、手写、语音与 SAPI 朗读的完整交互路径（隐藏窗口 + 按钮消息 + 模拟鼠标轨迹；TTS 朗读测试临时静音，不访问麦克风）。
- 四种模式预览图已生成并目视检查（见上）。测试详情、限制与未验证项见 [TEST_REPORT.md](TEST_REPORT.md)。

## 8. 已知边界

- **独立窗口，不是全局键盘注入器**：softkbd 的所有输入都写入自己的共享文本输入区；不通过 SendInput/TSF 向其它前台应用发送按键或候选。需要把文本送入其它应用时，可复制（Ctrl+C）或由上层再注入。
- 窗口为单线程消息循环 + 同步识别：手写约数毫秒到十几毫秒；T9/T26 毫秒级；语音示例约 2–4 秒、麦克风录音停止后同步等待相同时间，期间界面不刷新（已先重绘“正在识别”）；TTS 为异步不阻塞。
- 手写只支持单字；语音识别只做整段离线转写，结果受 Whisper small 模型限制（示例语音为 SAPI 合成朗读，真实麦克风与噪声/口音准确率未做人工验收）。TTS 使用系统 SAPI 语音，中文语音是否安装取决于 Windows 系统；不保证所有文本读音（多音字、数字、英文缩写）自然。
- 无 TTS 语速/音量/语音选择 GUI、无暂停/续读、无 SSML、无导出按钮（底层 API 已提供语速/音量/导出 WAV）。无系统托盘、无窗口置顶/停靠等桌面键盘定制。
- 未做真实键鼠手工验收、真实麦克风说话录音验收或扬声器听感验收；自测与 TTS 单元测试验证了消息/状态与数据输出。
- 第三方：hwr 的 PP-OCRv6/ONNX Runtime、asr 的 whisper.cpp/Whisper 模型许可同样适用于本窗口；SAPI 为 Windows 系统组件，不随仓库分发。
