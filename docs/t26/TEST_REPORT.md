# t26 测试验证报告

- 日期：2026-12-25（Asia/Shanghai）
- 版本：1.0.0
- 平台：Windows x64，PowerShell 7.7.1
- 编译器：`C:\msys64\ucrt64\bin\gcc.exe`（GCC 16.2.0，Rev6，MSYS2 UCRT64）
- 构建工具：UCRT64 CMake 4.4.5、Ninja 1.13.2、CTest 4.4.5
- Python（仅 CLI 黑盒测试）：3.14.0

本报告数字来自本机实际执行的命令；基准是墙钟时间，会随机器与负载波动。

## 1. 结论摘要

| 验证项 | 结果 |
|---|---|
| 从干净目录用 UCRT64 Release 配置并构建（pinyin9 + t26） | 成功，28 个构建步骤，零编译器告警 |
| CTest（6 个测试：pinyin9 3 个 + t26 3 个） | **6/6 通过**，总耗时 6.68s |
| `t26_unit`：C 单元/行为测试 | **849 项断言，0 失败** |
| `t26_cli_integration`：CLI 黑盒集成测试 | **37 项断言，0 失败** |
| `t26_gui_selftest`：GUI 自动交互自测 | **31 项检查，0 失败** |
| pinyin9 回归（unit / cli / gui） | 878 / 34 / 27 项仍全部通过 |
| GCC `-fanalyzer` 静态分析（t26_engine.c / t26_lexicon.c / t26_utils.c） | 无诊断，退出码 0 |
| 公开头文件示例 `t26_quickstart.exe` | 构建并运行成功 |
| T26 界面离屏预览 | `docs/images/t26-ui.png`（1280×780）生成并人工检查 |
| 词库与形态嵌入 | 运行时无需外部数据文件或网络 |

## 2. 复现命令

```powershell
cd D:\work\DSH\software\input\pinying
.\scripts\build_ucrt64.ps1 -Clean -RunTests
.\scripts\test_ucrt64.ps1 -SkipBuild -Benchmark
.\build\ucrt64\t26_tests.exe
python tests\test_t26_cli.py build\ucrt64\t26_cli.exe
.\build\ucrt64\t26_gui.exe --self-test build\ucrt64\t26_gui_selftest.log
Get-Content build\ucrt64\t26_gui_selftest.log
.\build\ucrt64\t26_quickstart.exe
.\build\ucrt64\t26_cli.exe --demo
.\build\ucrt64\t26_bench.exe
```

干净构建时 CMake 输出确认编译器为 `C:/msys64/ucrt64/bin/gcc.exe`（GNU 16.2.0），并构建 `pinyin9`、`t26` 两个静态库以及各自的 CLI、示例、测试、基准和 GUI。

## 3. CTest 结果

```text
Start 1: unit ................ Passed   0.39 sec
Start 2: cli_integration ..... Passed   0.83 sec
Start 3: gui_selftest ........ Passed   0.28 sec
Start 4: t26_unit ............ Passed   1.49 sec
Start 5: t26_cli_integration . Passed   3.23 sec
Start 6: t26_gui_selftest .... Passed   0.45 sec
100% tests passed, 0 tests failed out of 6
Total Test time (real) = 6.68 sec
```

## 4. T26 C 单元测试（`t26_tests.exe`）

```text
t26 1.0.0 — UCRT64 C11 unit tests
version_and_options                        PASS (9 checks)
input_validation                           PASS (17 checks)
full_pinyin                                PASS (146 checks)
abbreviation_and_mixed                     PASS (35 checks)
completion                                 PASS (28 checks)
boundaries                                 PASS (18 checks)
fuzzy                                      PASS (266 checks)
abbreviation_switch                        PASS (30 checks)
query_options                              PASS (15 checks)
prediction_and_context                     PASS (212 checks)
user_learning                              PASS (43 checks)
commit_validation_and_stats                PASS (27 checks)
maximum_input_and_separators               PASS (3 checks)

849 checks, 0 failure(s)
```

| 测试组 | 断言数 | 关键验证点 |
|---|---:|---|
| `version_and_options` | 9 | 版本、类别名、错误说明、默认选项、`init(NULL)` 安全 |
| `input_validation` | 17 | 非法字符拒绝、大小写、空白、65 字母拒绝/64 字母接受、NULL、纯分隔符按空输入、失败清零 |
| `full_pinyin` | 146 | 中国/你好/我爱你/今天天气很好/中国人；字段完整、排序单调、去重；`wan` 全拼优先 |
| `abbreviation_and_mixed` | 35 | `zg`、`nh`、`zgr`、`zguo`、`zhongg`、`wsm`、`nhm` 的精确匹配与 `abbreviated`/`keys`/`initials` |
| `completion` | 28 | `zhonggu`、`niha`、`zho`、`zgu` 补齐；`NO_COMPLETION` 行为 |
| `boundaries` | 18 | `xi'an` 仅西安（无先）；`xian` 有先与西安；`xi'a`；`zh'ongguo` 在关闭补齐/纠错时无候选 |
| `fuzzy` | 266 | `zhonhguo`/`nihap`/`zhonggup` 纠错；距离与 keys；罚分后排序；`NO_FUZZY`、`FORCE_FUZZY`；纯前缀不触发纠错 |
| `abbreviation_switch` | 30 | `NO_ABBREVIATION` 下 `zhongg` 只作全拼前缀补齐、`zg` 无候选、`zhongguo` 仍精确 |
| `query_options` | 15 | 候选截断 3/上限 64、beam=4、未知 flags、错误 `struct_size`、`NO_PREDICTION`、零初始化选项 |
| `prediction_and_context` | 212 | 冷启动、上下文预测、`ma` 首位与得分提升、重置、27 个内置上下文、`NO_PREDICTION` |
| `user_learning` | 43 | 反复上屏提升排序、统计计数、清空恢复、二元学习优先于内置规则、重置保留学习 |
| `commit_validation_and_stats` | 27 | 统计范围、空/超长提交拒绝、255 字节接受、用户词/二元计数、NULL、幂等释放 |
| `maximum_input_and_separators` | 3 | 64 字母、带分隔的 64 字母、65 字母拒绝 |

## 5. T26 CLI 黑盒集成测试

`python tests\test_t26_cli.py build\ucrt64\t26_cli.exe`：7 个测试组、37 项断言、0 失败。

| 测试组 | 验证要点 |
|---|---|
| `test_full_and_completion` | `zhongguo` 首选中国（精确）；`zhonggu`/`niha` 智能补齐及 `键: zhongguo`/`nihao`；`zhongguoren` 首选中国人 |
| `test_abbreviation_and_mixed` | `zg`/`nh` 简拼首选中国/你好并带“简拼/混拼”标记；`zhongg`/`zguo` 混拼首选中国 |
| `test_boundaries_and_fuzzy` | `xi'an` 首选西安且无“先”；`xian` 同时有先与西安；`zhonhguo`/`nihap` 纠错；`--no-fuzzy` 去掉纠错；`--force-fuzzy` 不覆盖精确中国 |
| `test_options_and_errors` | `--no-abbreviation` 下 `zhongg` 为补齐、`zg` 无候选；`--no-completion` 只留精确；非法字母/limit/选项退出码 2；`--help/--version` |
| `test_empty_query_predictions` | 空输入返回“你好”等预测并标注“下一词预测” |
| `test_interactive_prediction_and_reset` | 上屏“你好”后预测首位“吗”；连续 `#1` 得到“你好吗”；`r` 重置后 `ma` 回到冷启动排序 |
| `test_demo` | 演示退出码 0，包含全键盘/全拼/简拼/混拼/智能补齐/纠错/结束，且无乱码词 |

## 6. T26 GUI 自动交互自测（`t26_gui_selftest`）

命令：`build\ucrt64\t26_gui.exe --self-test build\ucrt64\t26_gui_selftest.log`（窗口隐藏，不抢焦点；CTest 通过 `tests/run_gui_selftest.cmake` 调用）。日志 31 项 PASS、0 项 FAIL：

```text
t26 GUI self-test (WM_LBUTTONDOWN hit-testing + engine)
PASS input box is a native EDIT control
PASS EDIT control is a child of the main window
PASS QWERTY key clicks nihao build code nihao
PASS nihao leads with exact full-pinyin 你好
PASS nihao also exposes a labelled completion candidate
PASS clicking candidate row inserts 你好 into EDIT
PASS candidate commit clears the code strip
PASS after 你好, top prediction is 吗
PASS context label tracks committed word
PASS QWERTY key clicks ma build code ma
PASS context boosts 吗 to first for ma
PASS exact alternative 马 remains available
PASS second candidate commit appends 吗 to 你好
PASS user model records words and a bigram
PASS QWERTY key clicks zhonggu build code zhonggu
PASS zhonggu smart-completes 中国 with target keys zhongguo
PASS backspace removes the trailing code letter
PASS zhongg exactly matches mixed spelling 中国
PASS apostrophe key inserts syllable separator
PASS separator key does not stack duplicate apostrophes
PASS clear-code returns to next-word predictions
PASS backspace with empty code deletes the last input character
PASS reset context keeps learned user words
PASS after reset, predictions fall back to user/starter words
PASS clear-learning resets user words, bigrams and context
PASS cold-start prediction is restored after clear-learning
PASS QWERTY clicks with apostrophe build code xi'a
PASS xi'a respects syllable boundary and matches 西安 as mixed spelling
PASS commit button inserts selected 西安 at the caret
PASS commit button clears code and updates context
PASS EDIT accepts direct text input

SUMMARY checks=31 failures=0
```

自测向主窗口发送真实 `WM_LBUTTONDOWN` / `WM_LBUTTONUP` 进入 `ui_hit_test` 与动作分发，再检查 `app.code`、候选缓存、EDIT 文本、`context_word` 与 `t26_get_stats` 计数。

界面预览由 `t26_gui.exe --screenshot <bmp>` 离屏调用同一 `ui_paint` 渲染 1280×780 逻辑画布生成（不截取桌面），BMP 转存为 `docs/images/t26-ui.png` 后人工查看：标题 `t26 / T26 全键盘拼音输入引擎`、输入框“你好”、当前编码 `zhonggu`、候选列表首项“中国（智能补齐，键 zhongguo）”、右侧 QWERTY 三行字母键 + `'` 分隔 / 退格 + 上屏首选按钮、底部状态栏“上下文：你好 | 用户词 1 · 二元 0”。本次未尝试系统级桌面点击/输入法候选窗的手工验收。

## 7. 行为验收记录

以下输出由 `build\ucrt64\t26_cli.exe --query ... --limit N` 实际执行得到（默认选项，冷启动或单独进程）：

| 输入 | 关键实际结果 |
|---|---|
| `zhongguo` | 1 中国（zhong guo，键 zhongguo，首字母 zg，精确）；随后中国人、中国队、中国政府、中国足协等补齐 |
| `zg` | 1 中国、2 这个、3 最高、4 整个、5 职工、6 祖国（均精确，简拼/混拼） |
| `zhongg` | 1 中国（精确，简拼/混拼，键 zhongg）、2 中共（精确）、3 中国队（补齐）… |
| `zguo` | 1 中国（精确，简拼/混拼，键 zguo）、2 祖国、3 战国 … |
| `zhonggu` | 1 中国（智能补齐，键 zhongguo）、2 中部（纠错）、3 中国人（智能补齐）、4 中毒（纠错）、5 中国队、6 中国政府 … |
| `xi'an` | 1 西安（xi an，键 xian，首字母 xa，精确）、2 西岸、3 西按 …；无“先” |
| `xian` | 1 先、2 县、3 向（补齐 xiang）…；20 个候选中同时包含“先”与“西安” |
| `zhonhguo` | 1 中国（纠错，编辑距离 1，键 zhongguo）、2 中过、3 种过 … |
| `nihap` | 1 你好（纠错，键 nihao）、2 你还 … |
| `zhonggup` | 1 中国（纠错，键 zhongguo）… |
| `nh` | 1 你好（精确，简拼，键 nh） |
| `nhma` | 1 你好吗（精确，混拼，键 nhma） |
| `wsm` | 1 为什么（精确，简拼，键 wsm） |
| `zgr` | 1 中国人（精确，简拼，键 zgr） |
| 上屏“你好”后 `ma` | 1 吗、2 马、3 骂、4 妈、5 嘛、6 买（补齐）；“吗”获得上下文加分 |
| 上屏“你好”后空输入 | 1 吗、2 世界、3 朋友、4 谢谢、5 你好、6 中国 |
| `zhongg --no-abbreviation` | 1 中国（智能补齐，键 zhongguo）、2 中共（补齐，键 zhonggong）、3 中国队 … |
| `zg --no-abbreviation --no-fuzzy` | 无候选 |
| `zhonggu --no-completion --no-fuzzy` | 1 中故（精确）…；无补齐候选 |
| `zhong1` | 退出码 2，stderr: `invalid letter (expected a-z, whitespace or apostrophe)` |

`examples/t26_quickstart.c` 链接静态库并运行的实际输出片段：

```text
t26 1.0.0: 21669 entries, 133446 forms
--- zhongguo ---
 1. 中国       zhong guo              zhongguo         zg        exact
 2. 中国人    zhong guo ren          zhongguoren      zgr       completion
 3. 中国队    zhong guo dui          zhongguodui      zgd       completion
--- zg ---
 1. 中国       zhong guo              zg               zg        exact (abbr)
 2. 这个       zhe ge                 zg               zg        exact (abbr)
```

## 8. 性能基准

命令：`build\ucrt64\t26_bench.exe`（Release，默认查询选项 20 候选，每次包含查询与候选释放；墙钟通过 `timespec_get` 读取；创建耗时为 3 次平均）。干净构建后最近一次运行：

```text
t26 1.0.0 benchmark (stdlib memory + CPU; results vary by machine)
create+load+forms+index+destroy: 101.652 ms average over 3 runs
lexicon: 21669 entries, 3510 chars, 18159 words, 133446 forms, 189960 trie nodes

prefix zho                          1774.4 us/query  (  114 queries, 0.202 s, 20 candidates)
full zhong                          3193.3 us/query  (   63 queries, 0.201 s, 20 candidates)
completion zhonggu                  6842.7 us/query  (   30 queries, 0.205 s, 20 candidates)
full zhongguo                       2135.8 us/query  (   94 queries, 0.201 s, 20 candidates)
abbrev zg                           1342.3 us/query  (  149 queries, 0.200 s, 20 candidates)
mixed zhongg                        3326.9 us/query  (   61 queries, 0.203 s, 20 candidates)
word zhongguoren                    4275.0 us/query  (   47 queries, 0.201 s, 20 candidates)
sentence 19 letters                 5059.5 us/query  (   40 queries, 0.202 s, 20 candidates)
typo zhonhguo (fuzzy)               3183.0 us/query  (   63 queries, 0.201 s, 20 candidates)
typo nihap (fuzzy)                  3924.1 us/query  (   51 queries, 0.200 s, 20 candidates)
```

解读与边界：

- 创建+索引约 100–120ms（调试阶段一次基线为 120ms，干净构建为 101.7ms，随后通过 `scripts\test_ucrt64.ps1 -Benchmark` 复跑一次为 114.5ms）：需要解析 21,669 词条、生成 133,446 个形态、构建 189,960 个 Trie 节点并做子树 top 合并。建议在应用启动或后台线程创建实例。
- 简拼 `zg` 约 1.3ms；全拼完整词 `zhongguo` 约 2.1ms；混拼/前缀补齐 `zhonggu` 约 6.8ms（需要枚举更多形态并做补齐罚分排序）；19 字母整句约 5.1ms。
- 纠错是回退路径：`zhonhguo` 约 3.2ms、`nihap` 约 3.9ms；纠错仅对 ≤16 字母且结果弱时触发，长串误键不会进入模糊搜索。
- 基准时延包含候选池分配、去重、指针排序与释放，数值随系统负载波动。

## 9. 数据与构建完整性

- 词库生成：`tools/build_lexicon.py --source <complete.json>` 产出 21,669 条（3,510 单字 + 18,159 多字词）；`data/lexicon.tsv` 552,391 字节，`src/lexicon_embed.inc` 790,946 字节。
- 上游原始 348,838 条；按一级字表过滤与按长度配额后得到 21,597 条基础数据，再合并人工 83 条（新增“中国人”，提高“你好”“你好吗”权重以改善 T26 简拼/混拼排序）。
- T26 从同一词库生成 133,446 个形态（`t26_get_stats.forms`），Trie 节点 189,960。
- 生成物哈希（本次最终版）：`data/curated.tsv` `3655b353d1fc7f95c1bb34ef25069e0dabc8cf5daa04d87b46bf106de1f929c1`；`data/lexicon.tsv` `402949844526b00c7da1e50fbc67bf3bf28c0c3d4f24bccd22083b3414c8c81f`；`src/lexicon_embed.inc` `b7e9b6f9920341529b9feee1384a1863598af09fc87d7e06f721106f72efbc86`。
- 重新生成校验以 `python tools/build_lexicon.py --source <complete.json> --check` 为准。

## 10. 结论与遗留风险

本次实现满足 T26 全键盘拼音输入引擎的要求：C11 独立静态库、全拼/简拼/混拼、音节边界、前缀智能补齐、全拼纠错、上下文预测与用户学习、公开 API、CLI、原生 26 键 GUI、设计/开发/接口文档，以及使用 `C:\msys64\ucrt64` 的实际编译和自动化测试验证；原有九宫格引擎的测试全部保持通过。

仍需如实说明的边界：

1. 简拼/混拼天然存在多词同键（`zg` 同时对应中国、这个、最高…），排序依赖语料权重与人工提升；不保证任意输入的第一候选都是用户期望。
2. 默认词库不含生僻字/繁体，多音字按词条读音覆盖；不实现整句语言模型。
3. 纠错只对完整全拼且 ≤16 字母、低置信输入生效；简拼误键与长串误键不纠错。
4. 创建耗时约 100ms、常驻内存约 40–60MB（由 133,446 个形态与 189,960 个 Trie 节点带来），高于 T9 引擎。
5. 未执行 ASan/UBSan（UCRT64 环境缺少可链接运行时）；T26 GUI 未做系统级真实鼠标/输入法候选窗手工验收，由真实窗口消息驱动的 31 项自测与离屏预览覆盖主要交互。
6. 同实例写操作需调用方串行化；当前只支持静态库构建。
