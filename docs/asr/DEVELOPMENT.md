# asr 开发文档 — 构建、测试、运行与维护

版本：asr 1.0.0（2026-12-25）

## 1. 环境

- Windows x64、PowerShell 7.7.1（或 Windows PowerShell 5.1，脚本兼容）
- MSYS2 UCRT64：`C:\msys64\ucrt64\bin`，GCC/G++ 16.2.0、CMake 4.4.5、Ninja 1.13.2、CTest 4.4.5
- Python 3.14（仅 CLI 黑盒测试与文档预览转换）
- 第三方源码随仓库提供：`third_party/whisper.cpp/`（whisper.cpp v1.9.6 子集）
- 第三方模型随仓库提供：`models/whisper/ggml-small-q5_1.bin`（约 181 MiB）
- 运行时不需要联网、不需要额外安装 whisper.cpp、不需要额外 DLL（asr 可执行文件静态链接 C++ 运行时）

## 2. 目录布局

| 路径 | 说明 |
|---|---|
| `include/asr.h` | 语音引擎公开头文件（识别、WAV、配置/选项/结果） |
| `include/asr_mic.h` | 可选麦克风采集辅助（WinMM，Windows） |
| `src/asr_engine.c` | 模型查找、whisper.cpp C API 调用、文本规范化、线程串行化 |
| `src/asr_wav.c` | RIFF/WAVE 解码、声道混合、线性重采样到 16 kHz |
| `src/asr_mic.c` | WinMM waveIn 录音、电平与时长查询 |
| `src/asr_utils.c` | 版本、错误文本、默认配置/选项、结果/WAV 释放 |
| `src/asr_cli.c` | 命令行：`--file` / `--demo` / `--mic` 与语言/模型/提示词选项 |
| `examples/asr_gui.c` | 原生 Win32 语音输入界面、自测与离屏预览 |
| `examples/asr_quickstart.c` | 公开 API 最小示例 |
| `tests/test_asr.c` | C 单元测试（CTest：`asr_unit`） |
| `tests/test_asr_cli.py` | CLI 黑盒测试（CTest：`asr_cli_integration`） |
| `tests/bench_asr.c` | 基准（模型加载与 3 段语音） |
| `audio/` | 6 段 SAPI 合成示例 WAV 与说明 `README.md` |
| `tools/generate_asr_audio.ps1` | 在本机用 SAPI（Microsoft Huihui Desktop）重新生成示例 WAV |
| `models/whisper/` | 模型、`README.md`、`SHA256SUMS`、OpenAI Whisper MIT 许可证 |
| `third_party/whisper.cpp/` | 上游源码子集、`LICENSE`、`PROVENANCE.md`、上游 README/AUTHORS |
| `docs/asr/` | 本目录文档与测试报告 |
| `docs/images/asr-ui.png` | 语音输入界面离屏预览（1160×780） |

## 3. 构建

### 3.1 脚本（与其它引擎一起）

```powershell
.\scripts\build_ucrt64.ps1 -Clean -RunTests     # 干净构建 + 12 个 CTest
.\scripts\build_ucrt64.ps1 -RunTests            # 增量构建 + CTest
.\scripts\test_ucrt64.ps1 -SkipBuild -Benchmark # CTest + 各引擎 C 测试 + 基准（含 asr_tests / asr_bench）
```

干净构建（2026-12-25，最终）：**90 个 Ninja 构建步骤，GCC 编译告警 0**。配置阶段第三方 whisper.cpp 自身会打印 2 条 CMake 提示（`cmake_minimum_required` 版本范围弃用提示、未安装 Git 导致 build-info 使用 unknown），不影响构建或运行。构建时间约 30 秒（16 并行）。

### 3.2 手动 CMake

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build\ucrt64 -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe `
  -DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe -DPINYIN9_BUILD_TESTS=ON
cmake --build build\ucrt64 --parallel 16
```

新增 asr 后项目启用 CXX 语言（`enable_language(CXX)`），GCC 默认使用同目录 g++。CMake 块（`CMakeLists.txt` 末尾）负责：

- 以 `EXCLUDE_FROM_ALL` 方式 `add_subdirectory(third_party/whisper.cpp)`；关闭上游 tests/examples/server，使用静态库、AVX2/FMA/F16C/BMI2/SSE4.2、无 OpenMP；
- Windows x64 下若 `CMAKE_SYSTEM_PROCESSOR` 为空则设为 `x86_64`，确保 ggml 选择 x86 CPU 后端而不是通用 C 回退（后者慢约 4 倍）；
- 对第三方目标加 `-w` 保持构建日志干净；本项目 asr 库仍用 `-Wall -Wextra -Wpedantic -Wshadow -Wconversion`；
- `asr_prepare_executable(target)` 把 C 可执行文件的链接器设为 C++ 并加 `-static`（MinGW），静态嵌入 libstdc++/libgcc/winpthread（最终 exe 只依赖 Windows 系统 DLL：KERNEL32/ADVAPI32/WINMM 与 UCRT）；
- 配置阶段用 `configure_file` 把 `audio/*.wav` 与 `models/whisper/ggml-small-q5_1.bin` 复制到构建目录 `audio\` 与 `models\whisper\`。

修改 whisper.cpp 源码/选项或模型后需重新配置 CMake（删除构建目录或重新执行 configure）。

### 3.3 目标

| 目标 | 产物 | 说明 |
|---|---|---|
| `asr`（别名 `asr::asr`） | `libasr.a` | C11 静态库；链接 whisper 静态库；含 `asr_mic` |
| `asr_cli` | `asr_cli.exe` | 命令行演示 |
| `asr_gui` | `asr_gui.exe` | Win32 语音输入界面（仅 WIN32） |
| `asr_quickstart` | `asr_quickstart.exe` | 最小 API 示例 |
| `asr_tests` | `asr_tests.exe` | 单元测试（155 项检查） |
| `asr_bench` | `asr_bench.exe` | 基准 |

## 4. 测试

```powershell
# 全部 CTest（12 个）
ctest --test-dir build\ucrt64 --output-on-failure

# 仅 asr
ctest --test-dir build\ucrt64 -R "^asr_" --output-on-failure

# 单独运行
.\build\ucrt64\asr_tests.exe                              # 约 20–25 s，155 项
python tests\test_asr_cli.py build\ucrt64\asr_cli.exe       # 约 30 s，52 项
.\build\ucrt64\asr_gui.exe --self-test build\ucrt64\asr_gui_selftest.log   # 约 11–13 s，20 项
.\build\ucrt64\asr_bench.exe                              # 约 10 s
```

当前结果：全部 **12/12 CTest 通过**（最终干净构建总耗时 101.74 s）；其中 asr 三个测试（asr_unit 22.60 s、asr_cli_integration 27.49 s、asr_gui_selftest 11.63 s）合计 61.72 s。各测试内容与限制见 [TEST_REPORT.md](TEST_REPORT.md)。

注意：

- 测试会真实加载约 181 MiB 模型并多次推理，耗时明显长于纯字符串测试；请给 CTest 留出 2 分钟左右总时间。
- 测试要求 `audio/\` 与 `models\whisper\` 能被找到：CMake 已复制到构建目录；若从项目根目录手动执行 exe，也会通过 exe 目录找到。
- GUI 自测**不访问麦克风**；如果要在自动化环境测麦克风，可调用 `asr_mic_start` 并立即 `asr_mic_stop`（可能得到 0 个采样，应预期 `ASR_ERR_NO_AUDIO` 或自行判断 count）。

## 5. 运行与分发

### 5.1 运行时文件

单个 asr 可执行文件至少需要：

```text
your_app.exe
models\whisper\ggml-small-q5_1.bin     （约 190 MB，必须）
```

以下文件仅供示例/演示/许可合规：

```text
audio\*.wav                              （asr_cli --demo、GUI 示例语音）
third_party\whisper.cpp\LICENSE、AUTHORS
models\whisper\LICENSE-openai-whisper.txt、SHA256SUMS
THIRD_PARTY_NOTICES.md
```

模型查找规则见 [API.md](API.md) 第 6 节；也可通过 `asr_config_t.model_path` / `ASR_WHISPER_MODEL` 指定任意 ggml Whisper 模型。GUI 与 CLI 查找示例音频 `audio/<name>.wav` 的顺序：exe 目录 `audio\`、exe 目录上两级/三级的 `audio\`、当前目录 `audio\`、编译期源码 `audio` 目录。

### 5.2 CLI

```powershell
.\build\ucrt64\asr_cli.exe --help
.\build\ucrt64\asr_cli.exe --version                     # asr 1.0.0
.\build\ucrt64\asr_cli.exe --file audio\asr_demo.wav
.\build\ucrt64\asr_cli.exe --file audio\meeting.wav
.\build\ucrt64\asr_cli.exe --file audio\weather.wav --language auto
.\build\ucrt64\asr_cli.exe --demo
.\build\ucrt64\asr_cli.exe --mic                        # 按 Enter 停止并识别
.\build\ucrt64\asr_cli.exe --file audio\weather.wav --beam 2 --threads 4
.\build\ucrt64\asr_cli.exe --file audio\asr_demo.wav --language en --translate
.\build\ucrt64\asr_cli.exe --model D:\models\ggml-base.bin --file audio\weather.wav
```

输出示例：

```text
== asr 1.0.0 离线语音转文字 ==
识别对象：audio/asr_demo.wav
原始音频：16000 Hz，1 声道；识别输入：3.46 s（16 kHz 单声道）
语言：zh（whisper 语言编号 1）
识别结果：你好，欢迎使用语音输入。
推理耗时：3.03 s
```

`--demo` 使用 4 段示例（asr_demo / weather / offline / settings），同时打印参考文本与识别结果并汇总逐字一致数量。退出码：0 成功；2 参数/文件/引擎/识别错误。

其它选项：`--language <zh|auto|en|...>`、`--prompt <text>`（`--prompt ""` 关闭内置提示）、`--beam <0-8>`、`--translate`、`--multi-segment`、`--threads <0-64>`、`--model <path>`。`--file`、`--demo`、`--mic` 互斥。

输出到 stdout 的是 UTF-8（程序启动时设置控制台代码页 CP_UTF8）。重定向到文件时 PowerShell 5 的 `>` 默认 UTF-16，建议用 PowerShell 7 或 `Out-File -Encoding utf8`。

### 5.3 GUI

```powershell
.\build\ucrt64\asr_gui.exe
.\build\ucrt64\asr_gui.exe --self-test build\ucrt64\asr_gui_selftest.log
.\build\ucrt64\asr_gui.exe --screenshot docs\images\asr-ui.bmp
```

- 大麦克风按钮或 `开始录音`：开始录音（默认设备，16 kHz 单声道，最长 60 秒，超时自动停止并识别）；再次点击 / `停止并识别` / Enter 停止并识别；录音时按 Esc 取消。
- 空闲时按 Space 开始录音；识别期间界面显示“正在识别，请稍候…”并同步等待约 2–4 秒。
- `示例语音`：依次加载 `audio/asr_demo.wav`、`audio/weather.wav`、`audio/offline.wav`，不需要麦克风；`重新识别` 对当前音频再次推理（音频交换后不会自动清空已有 EDIT 文本）。
- `上屏到输入框`：把当前识别结果追加到下方原生 EDIT（可编辑，最多 4096 字符）；`清空文本` 只清空 EDIT，不丢弃识别结果与音频。
- 波形：录音时每 50 ms 读取 `asr_mic_level` 更新最近 48 个电平；停止后显示整段音频的包络。
- 自测通过 `WM_LBUTTONDOWN/WM_LBUTTONUP` 发送实际按钮点击，走命中测试与全部处理函数；不访问麦克风。
- 预览：`--screenshot` 在隐藏窗口加载 `audio/asr_demo.wav` 真实识别并上屏，再离屏渲染 1160×780 BMP（不截取桌面）。`docs\images\asr-ui.png` 由该 BMP 转 PNG：

```powershell
.\build\ucrt64\asr_gui.exe --screenshot docs\images\asr-ui.bmp
python -c "from PIL import Image; Image.open('docs/images/asr-ui.bmp').convert('RGB').save('docs/images/asr-ui.png', optimize=True)"
Remove-Item docs\images\asr-ui.bmp
```

## 6. 示例语音与文本参考

`audio/README.md` 列出 6 段 WAV 的参考文本、时长与默认配置实测结果。要重新生成（声音、文件名、文本完全由脚本决定）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\generate_asr_audio.ps1
```

需要系统安装 `Microsoft Huihui Desktop`（zh-CN）SAPI 语音；脚本以 16 kHz、单声道、16-bit PCM 写出同名文件。不同 Windows 语音版本/语速可能产生不同波形与文本，重新生成后需要更新 `audio/README.md`、测试期望与测试报告。示例 WAV 由 SAPI 合成，不含真人录音。

## 7. 更新模型或 whisper.cpp

### 模型

1. 将新的 ggml 模型放到 `models/whisper/`（默认名 `ggml-small-q5_1.bin`）或任意路径；更新 `SHA256SUMS`、`models/whisper/README.md` 与 `THIRD_PARTY_NOTICES.md`。
2. 重新运行 CMake 配置以复制到构建目录；或运行时用 `--model` / `asr_config_t.model_path` / `ASR_WHISPER_MODEL` 指定。
3. 不需要重新编译即可换模型；whisper.cpp 支持多语言 ggml 模型。更换模型后准确率/文本/耗时可能变化，需更新测试和文档。

### whisper.cpp

- 上游新版本：下载归档 → 按 `third_party/whisper.cpp/PROVENANCE.md` 的范围替换 `CMakeLists.txt`、`cmake/`、`include/`、`src/`、`ggml/`（保留 `ggml/src/ggml-cpu` 等）；或仅调整本项目的 CMake 选项。
- 注意 C API 兼容：`whisper_full_params` 字段、`detect_language` 行为、`whisper_log_set` 签名可能变化；替换后按编译器报错与第 10 节说明适配 `src/asr_engine.c`。
- 更新 `PROVENANCE.md`、`LICENSE`（如上游更新版权年份）、`THIRD_PARTY_NOTICES.md` 与测试报告。

## 8. 可调参数

- 内置提示词：`src/asr_engine.c` 宏 `ASR_DEFAULT_PROMPT`。改动会影响简体/用词；测试只覆盖已知示例，修改后请重跑。
- 静音阈值：`asr_recognize_pcm` 中 `peak < 0.0008 || rms < 0.0003`。环境噪声大时可适当提高阈值，但可能吞掉轻声语音。
- 线程：`asr_config_t.threads` / `--threads`；默认 1..8。
- 声学输入格式：PCM 16 kHz；WAV 重采样为线性插值；不支持 float WAV/24-bit/压缩格式（可先转换）。
- GUI 同步识别（无后台线程）；如需流式/异步需自行扩展。
- 修改 `asr_wav.c` 的采样率范围/声道数限制时同步更新 API 文档。

## 9. 调试与常见错误

| 现象 | 原因/处理 |
|---|---|
| `无法创建引擎：whisper.cpp model missing... (-6)` | `models\whisper\ggml-small-q5_1.bin` 不存在或 `ASR_WHISPER_MODEL`/`--model` 路径无效；检查路径与 exe 所在目录 |
| GUI 弹窗“无法创建 asr 引擎” | 同上；GUI 从 exe 目录或源码树查找，单独拷走 exe 时需带 `models\whisper\` |
| CLI `--file` 返回“无法读取音频文件” | 路径错误、不是 WAV、非 16-bit PCM 或文件损坏；用 `asr_cli --help` 确认格式 |
| `识别结果：（未识别到语音）` | 音频近似静音（被能量阈值短路）或模型输出为空；检查麦克风音量/权限或换文件 |
| `无法开始录音：未检测到录音设备…` | 无输入设备或系统禁用了麦克风；在“设置→隐私→麦克风”允许桌面应用，检查默认输入设备 |
| `没有录到声音…` | 按下停止过快或设备未送出数据；多录一会儿重试 |
| `--language auto` 明显更慢 | 先做语言检测再一次转写，约两倍编码耗时；已知中文直接用默认 `zh` |
| 关闭提示词后出现繁体 | 模型倾向；保留默认内置提示词或自行做后处理 |
| 构建配置出现 whisper.cpp 的 CMake 提示 | 第三方 CMakeLists 的版本范围与 Git 缺失提示；编译器告警为 0，可忽略 |

## 10. 内部实现注意事项

- **whisper.cpp v1.9.6 的自动语言检测**：`params.language = NULL` 会触发检测并在检测后继续转写；`params.detect_language = true` 反而只检测不转写（返回空片段）。`asr_engine.c` 因此对 `auto` 设 `language = NULL` 且 `detect_language = false`。
- **静音路径的所有权**：`out->text` 接管堆字符串后必须把局部指针置 `NULL`，否则 `done:` 清理会重复释放；已修复并有单元测试覆盖。
- `whisper_log_set` 设置静默回调（全局）；若嵌入到已有日志系统的应用，可在集成层替换回调。
- 同一引擎的 `whisper_full` 必须在 `SRWLOCK` 内执行；`whisper_full_get_segment_text` 返回的指针在释放锁前复制到自己的 `raw` 缓冲，避免并发覆盖上下文结果。
- 第三方目标静音告警只作用于 `whisper/ggml*` 目标，不要全局加 `-w` 掩盖本项目告警。

## 11. FAQ

**Q：为什么识别不是实时的？**  
当前使用 whisper.cpp 整段推理，本机约 1 倍实时（2–4 秒语音需约 2.5–3.5 秒）。适合“说完一句→上屏”的语音输入，而非字幕级流式。可换更小模型（tiny/base）降低延迟但中文准确率下降。

**Q：为什么需要 181 MB 模型？能只发 exe 吗？**  
识别模型由 OpenAI Whisper small 提供，q5_1 已比全精度小很多；模型是运行时必须文件，不内嵌进 exe。可分发给最终用户的安装包或目录中随附模型和许可证。

**Q：模型可以商用吗？**  
OpenAI Whisper 权重为 MIT 许可，whisper.cpp 为 MIT；请保留版权与许可声明。模型按现状提供，不保证准确率或适用于特定用途。

**Q：怎样提高特定领域识别率？**  
可通过 `asr_options_t.initial_prompt` / `--prompt` 提供领域词提示（非训练）；或替换为在目标领域数据上微调的 ggml 模型；或在上层融合语言模型纠错。

**Q：示例音频算真实手写/语音测试吗？**  
不算真人语音：它们是 SAPI 合成朗读。项目没有真人麦克风长录音、噪声环境或口音测试；真实效果需在目标环境实测。

## 12. 发布清单

- [ ] 干净构建成功且 GCC 编译告警为 0。
- [ ] 全部 CTest 通过（当前 12 个：asr_unit / asr_cli_integration / asr_gui_selftest 全 PASS）。
- [ ] `asr_tests.exe` 155 项、`test_asr_cli.py` 52 项、GUI 自测 20 项全 PASS。
- [ ] `models/whisper/SHA256SUMS` 与模型文件校验一致（SHA-256 `ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb`）。
- [ ] 分发包包含 `models\whisper\ggml-small-q5_1.bin`、`LICENSE-openai-whisper.txt`、`third_party/whisper.cpp/LICENSE` 与 `THIRD_PARTY_NOTICES.md`。
- [ ] 文档中的版本、测试数字、哈希、性能已同步；`docs/images/asr-ui.png` 为当前 UI。
