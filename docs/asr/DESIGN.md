# asr 设计文档 — 离线语音输入（whisper.cpp + Whisper small q5_1）

版本：asr 1.0.0（2026-12-25）

## 1. 目标与定位

asr 是本项目第四个独立输入引擎：用户对着麦克风说一段话（或提供 WAV 文件），引擎在本地把它转写为 UTF-8 文本，供语音输入上屏。

- 不依赖网络；不调用任何云服务；不依赖拼音词库或手写引擎。
- **识别核心使用开源第三方库 whisper.cpp**（MIT，https://github.com/ggml-org/whisper.cpp ）及其 **Whisper small q5_1** ggml 模型（OpenAI Whisper，MIT）。
- 本项目不实现语音识别模型或解码算法。`src/asr_engine.c` 仅做：模型文件查找与加载、PCM 校验/钳制、`whisper_full` 参数封装、片段文本收集与中文标点规范化、错误映射、线程串行化。`src/asr_wav.c` 与 `src/asr_mic.c` 是输入适配。

## 2. 为什么选择 whisper.cpp

需求是“语音输入引擎使用开源库”。候选包括 Vosk、sherpa-onnx、whisper.cpp 等：

| 方案 | 优点 | 取舍 |
|---|---|---|
| whisper.cpp + small q5_1（选用） | C/C++ 源码、C API 简单稳定；MIT；UCRT64 GCC 可直接静态编译；仅需一个 ggml 模型文件；无运行时第三方 DLL；中文朗读准确率好；模型可替换 | 单次整段推理约 2–4 秒（本机），不是流式；模型约 181 MB；非实时听写 |
| Vosk small | 体积小、流式 | 小型中文模型准确率有限，预编译 MSVC DLL 与 GCC 工具链集成需额外适配 |
| sherpa-onnx 系列 | 中文模型强、可流式 | 运行时库与模型体系更重，集成面较大 |

whisper.cpp 满足离线、开源、可静态构建、接口清晰、中文可用的要求，因此选用。量化档 q5_1（190,085,487 字节）相对 tiny（32 MB）中文准确率明显提升（tiny 在 4 秒离线句子上出现多处错字；small q5_1 在 6 段示例上仅有一处同音字错误），相对全精度 small（约 465 MB）加载/推理更快、体积更小。

## 3. 总体架构

```text
  麦克风（WinMM waveIn）                    WAV 文件 / 内存字节
  asr_mic_start → 录 16 kHz/16-bit/单声道     asr_wav_load_file/memory
        │                                           │
        └──────────────► float PCM [-1,1] ◄────────┘
                         （WAV：混音 + 线性重采样到 16 kHz）
                                   │
                                   ▼
                    asr_recognize_pcm(engine, samples, count, options, out)
                                   │
                    参数校验 / 有限值检查 / 钳制 / 静音判断
                                   │
                     复制到工作缓冲（每调用独立）
                                   │
                 AcquireSRWLockExclusive（同一引擎串行化）
                                   │
                whisper_full(ctx, params, pcm, n)   ← whisper.cpp（开源库）
                     ctx 由 asr_create_ex 加载 ggml 模型一次
                                   │
                     读取 n_segments / 各片段文本 / lang_id
                                   │
                     ReleaseSRWLockExclusive
                                   │
                asr_normalize_text()：空白整理、中文去空格/全角标点
                                   │
                             asr_result_t
```

引擎对象（`struct asr_engine`）：`whisper_context*`、线程数、Windows `SRWLOCK`。模型只加载一次，可多次识别。

## 4. 模型与推理参数

模型文件：`models/whisper/ggml-small-q5_1.bin`（SHA-256 `ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb`），来自 `ggerganov/whisper.cpp` 的官方 ggml 量化文件，原样转发；来源/许可见 `models/whisper/README.md`。

`asr_create_ex`：

- 默认线程数：CPU 逻辑处理器数截断到 1..8（本机为 8）；配置可指定 1..64。
- `whisper_context_default_params()` 后设置 `use_gpu = false`，`whisper_init_from_file_with_params()`；失败返回 `ASR_ERR_MODEL`。
- `whisper_log_set` 安装静默日志回调，避免第三方日志污染命令行输出。
- 模型查找：显式 `model_path` → 环境变量 `ASR_WHISPER_MODEL` → exe 目录 `models\whisper\` → exe 目录上两级/三级 → exe 目录自身 → 当前目录 `models\whisper\` / 自身 → 源码目录。

`asr_recognize_pcm` 使用 `whisper_full_default_params()` 后设置：

| 参数 | 值/来源 | 说明 |
|---|---|---|
| `strategy` | `beam_size==0` 时 `WHISPER_SAMPLING_GREEDY`，否则 `WHISPER_SAMPLING_BEAM_SEARCH` | 默认贪心 |
| `n_threads` | 引擎配置（默认自动 1..8） | CPU 线程数 |
| `language` | 选项 `language`（默认 `zh`；`auto` → `NULL`） | 语言代码 |
| `detect_language` | `false` | **v1.9.6 行为**：`language == NULL` 会自动检测并继续转写；若设 `detect_language=true` 则只检测并立即返回空结果，因此保持 false |
| `translate` | 选项 `translate != 0` | 翻译为英文 |
| `initial_prompt` | 选项 `initial_prompt`；NULL → 内置提示；`""` → NULL | 内置：`以下是普通话的语音输入。语音输入、手写输入、键盘输入、设置、打开应用。` |
| `no_context` | `true` | 不在多次调用之间复用文本上下文 |
| `single_segment` | `!multi_segment`（默认 true） | 默认按单片段解码 |
| `no_timestamps` | `true` | 不请求时间戳 |
| `print_realtime/progress/special/timestamps` | `false` | 不向 stderr 打印 |
| `temperature` | `0.0f` | 其余温度回退参数保持默认 |
| `greedy.best_of` | `1`（贪心时） | 单路贪心，速度优先 |
| `beam_search.beam_size` | 选项 `beam_size`（1..8） | 束搜索时 |

内置提示词有两项作用：引导输出**简体中文**（不设提示时 small 模型对部分词语可能输出繁体，例如“天氣”）；提示语音输入领域的常用词（“语音输入/手写输入/键盘输入/设置/打开应用”），减少“输入→收入”一类同音误识。它不保证任何特定输出；需要中性转写可传 `initial_prompt=""`。内置提示是普通 Whisper prompt，不是定制训练的模型。

## 5. 音频输入

### 5.1 PCM 接口

`asr_recognize_pcm` 要求 16 kHz 单声道 float 采样（通常 [-1,1]）：

- 1..`INT_MAX` 个采样，少于 1600（0.1 s）→ `ASR_ERR_NO_AUDIO`；
- 含 NaN/Inf → `ASR_ERR_INVALID_AUDIO`；超出 [-1,1] 的值钳制到区间；
- 全部采样复制到本次调用所有的工作缓冲，避免 whisper 读取调用方内存或修改输入；
- 静音短路：峰值 < 0.0008 或 RMS < 0.0003 时直接返回 `text=""`、`segment_count=0`、`language_id=-1`、`inference_seconds=0`，不调用模型，避免 Whisper 对静音产生幻觉文本。

### 5.2 WAV 解码（`src/asr_wav.c`）

- 解析 RIFF/WAVE 块；`fmt ` 支持格式码 1（PCM）及 0xFFFE（EXTENSIBLE，子格式须为 PCM）；仅 **16-bit PCM**；声道 1..8；采样率 4,000..384,000 Hz；`data` 必须完整（截断报错）。
- 多声道取平均混为单声道；PCM16 除以 32768 转 float。
- 采样率非 16 kHz 时用线性插值重采样到 16 kHz（目标点数 = round(帧数 × 16000 / 原采样率)，最小 1 点）。线性插值实现简单、对语音足够；若要保留更高保真度，调用方应先以高质量重采样器转成 16 kHz PCM 后使用 `asr_recognize_pcm`。
- `asr_wav_load_file` 读取整个文件（最大 512 MB），路径为 UTF-8（Windows 下内部用宽字符 `_wfopen`）；打不开返回 `ASR_ERR_IO`。结果结构保存原始采样率/声道数。

### 5.3 麦克风采集（`src/asr_mic.c`，仅 Windows）

- 打开 `WAVE_MAPPER` 默认录音设备，格式 16 kHz、1 声道、16-bit PCM；分配一整块录音缓冲（默认 60 秒，上限 300 秒），`waveInPrepareHeader/waveInAddBuffer/waveInStart` 启动。
- `asr_mic_stop`：`waveInStop/waveInReset` 后读取 `dwBytesRecorded`，转为 float [-1,1] 返回（malloc 分配，`asr_samples_free` 释放），然后关闭设备。
- `asr_mic_level`：最近 100 ms 的 RMS × 4 钳制到 0..1，用于界面实时波形；`asr_mic_elapsed_ms` 返回录音时长。
- 错误（无设备、无法打开、Prepare/AddBuffer/Start 失败）写入中文 `errbuf` 并返回 `ASR_ERR_IO`；非 Windows 构建为返回错误的桩实现。

## 6. 文本后处理（`asr_normalize_text`）

Whisper 对中文的原始输出可能带前导/尾随空格、英文半角逗号/问号等，且片段拼接可能产生额外空白。`asr_normalize_text`：

- 始终：去掉首尾空白、连续空白折叠为单个空格。
- 当结果语言为中文（`language_id == whisper_lang_id("zh")`）时：
  - 删除与多字节（CJK/全角）字符相邻的空格；所有中文标点替换为全角 `，！？；：`（小数点保持原样）；
  - 不翻译、不改写文字内容；英文/其他语言保留词间空格，不做全角替换。

注意：关闭内置提示词后，中文输出可能含繁体字；这是模型行为，不由后处理修改。

## 7. API、所有权与线程模型

详见 [API.md](API.md)。

- `asr_engine_t` 不透明；一个引擎持有一个 `whisper_context` 和线程数；模型加载一次，可多次识别。
- `asr_recognize_pcm` 每次调用使用独立的输入副本、结果文本；成功时 `out->text` 由库分配，调用方必须用 `asr_result_free` 释放。
- whisper.cpp 的同一上下文不支持并发推理，因此引擎内用 `SRWLOCK` 将同引擎调用串行化；不同引擎各自串行但彼此可并行。`asr_destroy` 只能在所有调用结束后调用。
- `asr_wav_t` 与 `asr_mic_t` 由调用方单独管理生命周期，与引擎无关。

## 8. 资源与性能（本机 AMD Ryzen 7 5800H，8 线程，Windows x64 UCRT64 静态构建）

| 项目 | 实测/量级 |
|---|---|
| 模型磁盘大小 | 190,085,487 字节（约 181 MiB） |
| 引擎创建（加载模型） | 最终干净构建 111.13 ms（5 次平均）；另一次 127.10 ms |
| 识别 3.46 s `asr_demo.wav` | wall 2.921 s，speed ×1.18 realtime（另一次 3.129 s / ×1.10） |
| 识别 2.38 s `weather.wav` | wall 2.593 s，speed ×0.92 realtime（另一次 2.604 s） |
| 识别 4.03 s `offline.wav` | wall 2.828 s，speed ×1.42 realtime（另一次 2.888 s） |
| `--language auto` 2.38 s 语音 | 约 6.87 s（先做一次语言检测编码，再做转写） |
| 单次请求临时内存 | 输入 float 副本约 4 B/采样（60 s 约 3.84 MB）+ whisper.cpp 内部工作内存 |

识别延迟随 CPU、线程数和系统负载变化；这是整段离线推理，非流式。

## 9. 测试设计

- **C 单元测试**（`tests/test_asr.c`，155 项检查）：版本/配置/选项默认值与非法参数；模型缺失错误；WAV 内存解码（16/48/8/22.05 kHz、单/双声道、零帧、8-bit、截断、缺 data、非 RIFF）；WAV 文件与 6 个示例资产完整性；3 段实际语音识别（文本、片段数、语言 id、时长、推理耗时）；验证错误顺序、静音短路、NaN/Inf、beam=2、空提示词；两个线程并发调用同一引擎的串行化与结果正确性。
- **CLI 黑盒测试**（`tests/test_asr_cli.py`，52 项检查）：版本/帮助/许可提示；`--file` 输出格式与 4 段语音（含 `--language auto`、`--beam 2 --threads 4`）；`--demo` 4 段；缺失/损坏 WAV、缺失模型、错误环境变量、非法选项。
- **GUI 自测**（`asr_gui.exe --self-test`，20 项检查）：不访问麦克风，使用真实按钮点击消息与 3 段示例 WAV，覆盖空闲状态、示例载入、识别文本/语言/时长、上屏追加、重新识别、清空文本保留结果、直接编辑 EDIT。**麦克风录音与实时波形未在自动化中验证**（本机仅验证了 waveIn 打开后立即停止的错误处理，没有真人对着麦克风说话）。
- **基准**（`asr_bench.exe`）：模型创建耗时与 3 段语音的墙钟/推理耗时、实时倍率。
- 识别效果只基于 6 段 SAPI 合成朗读语音；不代表嘈杂环境/真实口音人群准确率。

## 10. 已知边界与取舍

- 通用 Whisper small 量化模型，不是中文领域微调模型；对清晰朗读表现好，对噪声、口音、口语化长句、专有名词/生僻词可能出错；同音字（如“输入/收入”）可能误识。
- 内置提示词偏向简体中文及若干常用词，可能影响措辞；关闭后可能出现繁体字。
- 非流式：录音结束才开始识别，界面同步等待 2–4 秒；长语音（接近 60 秒）会更慢且结果面板只显示有限行（完整结果仍保存在内存与上屏 EDIT 中）。
- 模型约 181 MB，推理内存占用较高；仅 CPU（`use_gpu=false`）。
- 静音阈值是简单能量判断，不能替代 VAD；很小的耳语可能被当成静音返回空文本。
- WAV 仅支持 16-bit PCM；其他编码（浮点、ADPCM、24-bit、压缩格式）需先转换。
- 麦克风辅助仅 Windows WinMM；没有热插拔/设备切换界面，始终使用默认输入设备；依赖系统麦克风隐私权限。
- 没有真实麦克风长录音/噪声测试；示例 WAV 是 SAPI 合成语音。未做非 Windows 运行时测试。
- 第三方许可：whisper.cpp（MIT）、OpenAI Whisper 模型权重（MIT）；再分发保留相应声明与许可证。

## 11. 扩展方向

- 支持更大/更新 ggml 模型（通过路径/CLI 选项即可，无需改代码）；或加入中文专用微调模型。
- 后台线程异步识别 + 流式/分段增量结果；VAD 端点检测；录音设备选择。
- 更丰富后处理：数字/日期格式化、标点恢复、可选繁体→简体转换（不改变模型输出的原始内容时需在 API 中显式提供）。
- 支持更多音频格式（24-bit/float WAV、其它容器由外部解码）。
- Linux/macOS 麦克风采集后端。
