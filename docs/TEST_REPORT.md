# pinyin9 测试验证报告

- 日期：2026-12-25（Asia/Shanghai）
- 版本：1.0.0
- 平台：Windows x64，PowerShell 7.7.1
- 编译器：`C:\msys64\ucrt64\bin\gcc.exe`（GCC 16.2.0，Rev6，MSYS2 UCRT64）
- 构建工具：UCRT64 CMake 4.4.5、Ninja 1.13.2、CTest 4.4.5
- Python（仅测试/词库工具）：3.14.0

本报告的所有数字来自本机实际执行的命令；基准是墙钟时间，会随机器和负载波动。

> 说明：本文件主体是 pinyin9 的验证报告，并在后续追加了 T26 的概要。手写引擎（hwr）、语音引擎（asr）、虚拟软键盘（softkbd）与文字转语音（tts）的验证记录单独见 [手写测试报告](hwr/TEST_REPORT.md)、[语音测试报告](asr/TEST_REPORT.md) 与 [softkbd/tts 测试报告](softkbd/TEST_REPORT.md)。hwr 2.0 改用开源 PP-OCRv6 模型 + ONNX Runtime，asr 1.0 使用开源 whisper.cpp + Whisper small q5_1 模型，softkbd 集成四种输入方式并新增基于 Windows SAPI 5 的朗读/停止/WAV 导出（tts 1.0）。当前从干净目录重新构建为 **97 个构建步骤、GCC 编译告警 0**（配置阶段另有 2 条第三方 whisper.cpp 的 CMake 提示），`ctest` 为 **14/14 通过**（新增 `hwr_*` 3 个、`asr_*` 3 个、`tts_unit` 与 `softkbd_gui_selftest`）。下文中第 3 节「6/6」与 CTest 输出是 T26 轮次的历史记录，手写/语音/虚拟软键盘的旧结论已被后续版本取代。

## 1. 结论摘要

| 验证项 | 结果 |
|---|---|
| 从干净目录用 UCRT64 Release 配置并构建 | 成功，加入 hwr 2.0、asr 1.0、tts 1.0 与 softkbd 1.0 后为 97 个构建步骤（pinyin9 + t26 + hwr + asr + tts + softkbd + whisper.cpp），GCC 编译零告警 |
| CTest（pinyin9/t26/hwr/asr/tts/softkbd 共 14 个） | **14/14 通过**（当前，总耗时 152.47 s）；T26 轮次为 6/6 |
| pinyin9 C 单元/行为测试 | **878 项断言，0 失败** |
| pinyin9 CLI 黑盒集成测试 | **34 项断言，0 失败** |
| pinyin9 GUI 自动交互自测 | **27 项检查，0 失败** |
| t26（T26 全键盘）验证 | 849 项单元断言、37 项 CLI 断言、31 项 GUI 检查全部通过；详见 [T26 测试报告](t26/TEST_REPORT.md) |
| hwr（离线手写单字识别，PP-OCRv6 + ONNX Runtime）验证 | 5,132 项单元检查、107 项 CLI 检查、22 项 GUI 检查全部通过；3,500 个示例模板 top1 3,448（top5 3,497）；详见 [手写测试报告](hwr/TEST_REPORT.md) |
| asr（离线语音输入，whisper.cpp + Whisper small q5_1）验证 | 155 项单元检查、52 项 CLI 检查、20 项 GUI 检查全部通过；6 段 SAPI 合成示例语音 5 段逐字一致、1 段数字写法差异；详见 [语音测试报告](asr/TEST_REPORT.md) |
| tts（文字转语音输出，Windows SAPI 5）验证 | 92 项单元检查全部通过；默认选中 Microsoft Huihui Desktop；导出 16 kHz 单声道 16-bit PCM WAV 110,606 字节/3.46 s/峰值 28023；静音下异步朗读 speaking 状态与停止通过；详见 [softkbd/tts 测试报告](softkbd/TEST_REPORT.md) |
| softkbd（虚拟软键盘：九宫格/26 键/手写/语音 + 朗读）验证 | 47 项 GUI 交互自测全部通过（T9/T26/手写鼠标轨迹/语音示例识别上屏/朗读异步开始与停止/WAV 导出/清空与直接编辑）；四模式预览图已生成并目视检查；未做真实键鼠/麦克风/扬声器听感人工验收 |
| GUI 离屏预览 | `docs/images/ui-demo.png`（1080×760）生成并检查 |
| GCC `-fanalyzer` 静态分析（三个库源文件） | 无诊断，退出码 0 |
| 公开头文件 C 快速开始示例 | 构建并运行成功（`pinyin9_quickstart.exe`） |
| 词库嵌入/离线运行 | 运行时无需外部数据或网络 |

## 2. 复现命令

```powershell
cd D:\work\DSH\software\input\pinying
.\scripts\build_ucrt64.ps1 -Clean -RunTests
.\scripts\test_ucrt64.ps1 -SkipBuild -Benchmark
python tests\test_cli.py build\ucrt64\pinyin9_cli.exe
.\build\ucrt64\pinyin9_quickstart.exe
.\build\ucrt64\pinyin9_cli.exe --demo
.\build\ucrt64\pinyin9_gui.exe --self-test build\ucrt64\gui_selftest.log
Get-Content build\ucrt64\gui_selftest.log
# 手工演示：.\build\ucrt64\pinyin9_gui.exe
# 离屏生成预览：.\build\ucrt64\pinyin9_gui.exe --screenshot docs\images\ui-demo.bmp

# T26 全键盘引擎（独立库/CLI/GUI/测试）
.\build\ucrt64\t26_cli.exe --demo
.\build\ucrt64\t26_tests.exe
.\build\ucrt64\t26_gui.exe --self-test build\ucrt64\t26_gui_selftest.log
.\build\ucrt64\t26_bench.exe
```

干净构建时 CMake 输出确认使用 `C:/msys64/ucrt64/bin/gcc.exe`，编译器标识为 GNU 16.2.0。

## 3. CTest 与单元测试

`ctest --test-dir build\ucrt64 --output-on-failure` 的结果：

```text
Start 1: unit ................ Passed
Start 2: cli_integration ..... Passed
Start 3: gui_selftest ........ Passed
Start 4: t26_unit ............ Passed
Start 5: t26_cli_integration . Passed
Start 6: t26_gui_selftest .... Passed
100% tests passed, 0 tests failed out of 6
Total Test time (real) = 6.68 sec
```

`build\ucrt64\pinyin9_tests.exe` 详细结果：

| 测试组 | 结果 | 断言数 |
|---|---|---:|
| `version_and_mapping` | PASS | 26 |
| `input_validation` | PASS | 18 |
| `exact_and_sentence` | PASS | 120 |
| `ambiguity_and_ngram_composition` | PASS | 12 |
| `completion` | PASS | 155 |
| `fuzzy_fallback` | PASS | 251 |
| `query_options_and_limits` | PASS | 19 |
| `prediction_and_context` | PASS | 203 |
| `user_learning` | PASS | 43 |
| `commit_validation_and_stats` | PASS | 26 |
| `maximum_input_and_separators` | PASS | 5 |
| **合计** | **全部 PASS** | **878** |

断言覆盖包括：26 字母键位边界、u/v→8、拼音转数字与缓冲区；非法数字/字母、分隔符、空输入、65 位拒绝、64 位接受；“中国/是/的/你好”等精确词；“我爱你/今天天气很好/我想你”整句；“先/西安”歧义；补齐（中、中国、想、下及关闭补齐）；三类编辑距离 1 纠错及开关；候选数、beam、未知 flags、struct_size、NO_PREDICTION；上下文预测与 27 组内置上下文；冷启动/重置/清空；用户词频和二元学习；提交长度 1/255/256；NULL 处理与幂等释放。

### 3.1 静态分析

```powershell
gcc -std=c11 -O0 -Iinclude -Isrc -Wall -Wextra -Wpedantic -fanalyzer -c src\pinyin9_engine.c
gcc -std=c11 -O0 -Iinclude -Isrc -Wall -Wextra -Wpedantic -fanalyzer -c src\pinyin9_lexicon.c
gcc -std=c11 -O0 -Iinclude -Isrc -Wall -Wextra -Wpedantic -fanalyzer -c src\pinyin9_utils.c
```

三个命令均无输出诊断、退出码 0。

### 3.2 未执行的验证

本机 UCRT64 工具链没有提供可链接的 `libasan`/`libubsan` 运行时（`C:\msys64\ucrt64\bin` 中无对应 DLL，`gcc -print-file-name=libasan.dll` 只返回名称），所以本次**没有**运行 AddressSanitizer/UBSan，也不声称通过内存消毒器。当前替代证据是：零告警编译、GCC 静态分析、878 项单元断言、34 项 CLI 断言与 27 项 GUI 自测。在具备 sanitizer 运行时的平台上再跑 ASan/UBSan 是发布前的建议补充。

桌面自动化方面，本次尝试通过 CUA 启动并点击 `pinyin9_gui.exe` 时，应用访问审批超时、未获得授权；按工具要求没有重试或改用脚本模拟真实桌面输入。因此 GUI 验收采用两条不依赖桌面焦点/授权的方式：① `gui_selftest` 向真实主窗口发送 `WM_LBUTTONDOWN` / `WM_LBUTTONUP` 完成命中测试、候选上屏、EDIT 文本与学习状态检查；② `--screenshot` 离屏渲染同一绘制函数生成预览，经人工查看确认布局。未完成的部分仅是 OS 级真实鼠标/键盘队列与系统输入法候选窗的手工点测。

## 4. CLI 黑盒集成测试

`python tests\test_cli.py build\ucrt64\pinyin9_cli.exe`：8 个测试组、34 项断言、0 失败。

| 测试组 | 验证要点 |
|---|---|
| `test_completion` | `9466` 的首选“中”、第二“中国”、标注“智能补齐”、补全数字/拼音、无乱码词 |
| `test_exact_and_sentence` | `962464` 首选“我爱你”；19 位整句首选“今天天气很好” |
| `test_fuzzy` | `64427` 首选“你好（纠错，64426）”；`--no-fuzzy` 去掉纠错；`--force-fuzzy` 追加纠错且精确“你好”仍第一 |
| `test_options_and_errors` | `--no-completion`、非法数字退出码 2、非法 limit/选项退出码 2、`--help`、`--version` |
| `test_empty_query_predictions` | 空输入返回预测并标注“下一词预测” |
| `test_cold_vs_context_interactive` | 冷启动 `62` 第一“那”；上屏“你好”后预测与 `62` 第一均为“吗”，仍提供“那” |
| `test_repl_continuous_selection_and_reset` | 连续 `#1` 得到“你好吗”；`r` 后 `62` 回到冷启动排名 |
| `test_demo` | 演示退出码 0，包含统计、补齐、纠错、结束段，且纠错段不出现坏数据 |

### 4.1 GUI 自动化自测（gui_selftest）

命令：`build\ucrt64\pinyin9_gui.exe --self-test build\ucrt64\gui_selftest.log`（CTest 通过 `tests/run_gui_selftest.cmake` 调用，窗口隐藏，不抢焦点）。自测日志 `build\ucrt64\gui_selftest.log` 共 27 项 PASS、0 项 FAIL，摘要如下：

```text
pinyin9 GUI self-test (WM_LBUTTONDOWN hit-testing + engine)
PASS input box is a native EDIT control
PASS EDIT control is a child of the main window
PASS nine-key clicks 64426 build code 64426
PASS 64426 leads with exact 你好
PASS 64426 also exposes a labelled completion candidate
PASS clicking candidate row inserts 你好 into EDIT
PASS candidate commit clears the code strip
PASS after 你好, top prediction is 吗
PASS context label tracks committed word
PASS nine-key clicks 62 build code 62
PASS context boosts 吗 to first for 62
PASS exact alternative 那 remains available
PASS second candidate commit appends 吗 to 你好
PASS user model records words and a bigram
PASS nine-key clicks 9466 build code 9466
PASS 9466 smart-completes 中 with target digits 94664
PASS 9466 also smart-completes the whole word 中国
PASS backspace removes two code digits
PASS separator key 1 inserts apostrophe
PASS separator keys do not stack duplicate apostrophes
PASS clear-code returns to next-word predictions
PASS backspace with empty code deletes the last input character
PASS reset context keeps learned user words
PASS after reset, predictions fall back to user/starter words
PASS clear-learning resets user words, bigrams and context
PASS cold-start prediction is restored after clear-learning
PASS EDIT accepts direct text input

SUMMARY checks=27 failures=0
```

覆盖链路：九键点击 → 编码规范化 → 候选排序与类别 → 候选行点击上屏 → 原生 EDIT 文本 → 下一词预测/上下文 → 再次点击九键 → 补齐 → 退格/分隔/清空 → 上下文与用户学习控制。所有点击都通过窗口消息进入 `WM_LBUTTONDOWN` 的真实 `ui_hit_test` 分支，而不是直接调用内部动作函数。

界面预览由 `pinyin9_gui.exe --screenshot docs\images\ui-demo.bmp` 离屏生成（1080×760），再转存为 `docs/images/ui-demo.png`。预览展示状态：输入框“你好”、当前编码 `9466`、候选“中 / 中国 / 种 / 重 / 众 / 重要 / 中心 / 重大”（全部标注“智能补齐”）、上下文“你好”、用户词 1 / 二元 0。该预览在最终代码上重新生成并人工检查，未使用系统桌面截图。

## 5. 行为验收记录

以下输出由 `build\ucrt64\pinyin9_cli.exe --query ... --limit N` 实际执行得到：

| 输入/操作 | 关键实际结果 |
|---|---|
| `--query 9466 --limit 8` | 1 中（补齐，94664）、2 中国（补齐，94664486）、3 种、4 重、5 众、6 重要、7 中心、8 重大 |
| `--query 9426 --limit 64` | 第 1 小，第 3 先（xian，9426），第 25 西安（xi an，9426） |
| `--query 962464 --limit 6` | 1 我爱你（wo ai ni，962464，精确），2 我并，3 我兵… |
| `--query 5468426842674436426 --limit 8` | 1 今天天气很好（精确），其后才是其它切分和补齐 |
| `--query 64427 --limit 6` | 1 你好（纠错，64426），2 你还，3 你高… |
| `--query 644267 --limit 5` | 1 你好（纠错；输入多一位 7，删除后为 64426） |
| `--query 6442667 --limit 5` | 1 你好吗（纠错；更正为 6442662） |
| 冷启动 `62` | 1 那、2 吗、3 拿… |
| 上屏“你好”后查询 `62` | 1 吗（精确，上下文加分）、2 那… |
| 上屏“你好”后直接预测 | 1 吗、2 世界、3 朋友、4 谢谢… |
| 连续 `#1` 预测上屏 | 当前文本“你好吗” |
| 交互 `r` 后查询 `62` | 1 那（上下文已清，用户学习保留） |
| 反复上屏“吗”5 次并清上下文后查询 `62` | 1 吗（用户词频提升；见单元测试 `user_learning`） |
| `--query 1` | 退出码 2，stderr: `invalid digit (expected 2-9, whitespace or apostrophe)` |

`examples/quickstart.c` 链接静态库并运行的实际输出片段：

```text
--- 9466 completion ---
 1. 中            zhong        94664       completion
 2. 中国         zhong guo    94664486    completion
 3. 种            zhong        94664       completion
--- 64427 fuzzy ---
 1. 你好         ni hao       64426       fuzzy
--- after 你好: 62 ---
 1. 吗            ma           62          exact
 2. 那            na           62          exact
```

## 6. 性能基准

命令：`build\ucrt64\pinyin9_bench.exe`（Release，默认查询选项，每次包含查询与候选释放；墙钟通过 `timespec_get` 读取）。最近一次运行：

```text
create+load+index+destroy: 19.418 ms average over 5 runs
lexicon: 21669 entries, 3510 chars, 18159 words, 32879 trie nodes

prefix 94                              11.9 us/query  ( 2000 queries, 0.024 s, 20 candidates)
exact xiang                          3218.6 us/query  (   78 queries, 0.251 s, 20 candidates)
completion 9466                      1678.3 us/query  (  150 queries, 0.252 s, 20 candidates)
word zhongguo                        2116.4 us/query  (  119 queries, 0.252 s, 20 candidates)
sentence 19 digits                   5872.7 us/query  (   43 queries, 0.253 s, 20 candidates)
typo 64427 (fuzzy)                   4244.4 us/query  (   48 queries, 0.204 s, 20 candidates)
extra digit 644267 (fuzzy)           7341.2 us/query  (   28 queries, 0.206 s, 20 candidates)
long typo 19 digits (fuzzy)         79465.5 us/query  (    2 queries, 0.159 s, 20 candidates)
```

解读与边界：

- `prefix 94` 只有空路径起点，不做多步 DP，约 0.012ms；典型 5 位输入约 1.7–3.2ms；19 位整句约 5.9ms。
- 短纠错 4.2–7.3ms 是回退路径的代价；19 位误键约 79ms，因为要重查数百个编辑距离 1 的邻居。
- 补充极端输入探测：`94` 重复 31 次再以 `97` 结尾的 64 位误键串单次约 0.70s（PowerShell `Measure-Command`），仍能返回纠错候选。长输入纠错是已知最坏时延，后续可通过限制回退范围或并行变体优化。
- 创建耗时在不同运行中约 15–26ms（5 次平均），受系统堆/调度影响；单次查询时延在小数点后一位上也有波动。
- 调试过程中曾定位并修复两个性能问题：候选池线性去重改为哈希表；`qsort` 直接搬移约 900 字节候选改为排序指针。上表是修复后的结果。

## 7. 数据与构建完整性

- 词库生成：`tools/build_lexicon.py --source <complete.json>` 产出 21,669 条（3,510 单字 + 18,159 多字词）；最终 TSV 552,391 字节，内嵌 `.inc` 790,946 字节。
- 上游原始 348,838 条；按一级字表过滤与按长度配额后得到 21,597 条基础数据，再合并人工 83 条。
- 生成器会校验 `data/curated.tsv` 的三列格式、拼音字母集、正权重与字表白名单；人工词条在生成时做 `(text,pinyin)` 合并取最大权重。
- 生成物哈希（加入 T26 高频词后的最终版）：`data/curated.tsv` `3655b353d1fc7f95c1bb34ef25069e0dabc8cf5daa04d87b46bf106de1f929c1`；`data/lexicon.tsv` `402949844526b00c7da1e50fbc67bf3bf28c0c3d4f24bccd22083b3414c8c81f`；`src/lexicon_embed.inc` `b7e9b6f9920341529b9feee1384a1863598af09fc87d7e06f721106f72efbc86`。
- 重新生成的最终校验以 `python tools/build_lexicon.py --source <complete.json> --check` 为准（见开发文档）。

## 8. 结论与遗留风险

本次实现满足任务要求：C 语言九宫格拼音输入引擎、可用的智能补齐（音节和整词）、上下文预测与用户学习、公开 API、原生 Win32 图形演示程序（输入框 + 九键控制 + 候选列表 + UI 自测）、设计/开发/接口文档，以及使用 `C:\msys64\ucrt64` 的实际编译和自动化测试验证。

仍需如实说明的边界：

1. 候选排序依赖启发式参数与新闻语料先验，不保证任意新句子的第一候选都是自然语言最优；“我爱你”“今天天气很好”等整句由人工补充词条保证。
2. 默认词库不含生僻字/繁体；多音字覆盖有限。
3. 未执行 ASan/UBSan；后续发布建议在具备运行时的平台补跑。
4. 超长误键输入的纠错回退时延可达数百毫秒，短输入与正常查询在毫秒级。
5. 同实例写操作需调用方串行化；当前默认只支持静态库构建。
6. GUI 为 Windows 原生演示程序；本次未完成 CUA 桌面真实点击/输入法候选窗手工验收（审批超时），已用真实窗口消息驱动的 GUI 自测与离屏预览覆盖主要交互。
