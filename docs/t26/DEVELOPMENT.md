# t26 开发文档

面向需要构建、测试、修改词库或扩展 T26 引擎的开发者。算法原理见 [设计文档](DESIGN.md)，逐函数说明见 [接口文档](API.md)，实测结果见 [测试报告](TEST_REPORT.md)。

## 1. 开发环境

| 工具 | 路径 / 版本（本机验证） |
|---|---|
| 操作系统 | Windows 11 x64，PowerShell 7.7.1 |
| 编译器 | `C:\msys64\ucrt64\bin\gcc.exe`，GCC 16.2.0（Rev6，MSYS2 UCRT64） |
| CMake / CTest | `C:\msys64\ucrt64\bin\cmake.exe` 4.4.5、`ctest.exe` 4.4.5 |
| Ninja | `C:\msys64\ucrt64\bin\ninja.exe` 1.13.2 |
| Python（仅集成测试） | 3.14.0（标准库；本机 `C:\Users\<用户名>\AppData\Local\Programs\Python\Python314\python.exe`） |

T26 库本身是标准 C11，只依赖 C 标准库与 `libm`（非 Windows 平台由 CMake 自动链接 `m`）；Windows API 只出现在 CLI 的控制台 UTF‑8 设置与 GUI 中。本机系统 PATH 默认没有 UCRT64 工具，统一使用项目脚本或先把 `C:\msys64\ucrt64\bin` 放到 PATH 最前。

## 2. 构建

### 2.1 一键脚本（推荐）

在项目根目录 `D:\work\DSH\software\input\pinying` 执行：

```powershell
.\scripts\build_ucrt64.ps1 -RunTests
```

脚本使用 UCRT64 GCC + Ninja + Release 配置到 `build\ucrt64`，会同时构建 `pinyin9` 与 `t26` 两个库及其 CLI、示例、测试、基准和 GUI（Windows）。`-Clean` 只清理项目 `build\` 下的目录；`-BuildType Debug` 可切换配置。

### 2.2 手动 CMake

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build\ucrt64 -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe `
  -DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe
cmake --build build\ucrt64 --parallel
```

只构建 T26 目标：

```powershell
cmake --build build\ucrt64 --target t26 t26_cli t26_gui t26_tests t26_bench
```

### 2.3 不通过 CMake 直接编译（T26）

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
gcc -std=c11 -O2 -Iinclude -Isrc `
  src/t26_engine.c src/t26_lexicon.c src/t26_utils.c `
  src/t26_cli.c -o t26_cli_direct.exe
```

`src/t26_lexicon.c` 通过 `#include "lexicon_embed.inc"` 使用生成的内嵌词库，因此必须把 `src` 加入头文件搜索路径（`-Isrc`）。GUI 额外需要 `-DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN` 并链接 `user32 gdi32 comctl32 shell32`，由 CMake 目标自动处理。

### 2.4 构建产物

| 产物 | 用途 |
|---|---|
| `build\ucrt64\libt26.a` | T26 静态库（CMake 别名 `t26::t26`），宿主链接 |
| `build\ucrt64\t26_cli.exe` | 单次查询 / 交互 REPL / `--demo` |
| `build\ucrt64\t26_quickstart.exe` | `examples/t26_quickstart.c` 公开 API 示例 |
| `build\ucrt64\t26_gui.exe` | 原生 Win32 26 键界面演示、GUI 自测与离屏预览 |
| `build\ucrt64\t26_tests.exe` | C 单元/行为测试（可直接运行看每组 PASS 与断言数） |
| `build\ucrt64\t26_bench.exe` | 性能基准（非 CTest 常规测试） |

## 3. 测试与验证

### 3.1 一条命令跑完

```powershell
.\scripts\test_ucrt64.ps1 -Benchmark
```

脚本依次运行 CTest（全部 6 个测试：pinyin9 的 `unit`、`cli_integration`、`gui_selftest`，以及 T26 的 `t26_unit`、`t26_cli_integration`、`t26_gui_selftest`），随后直接运行 `pinyin9_tests.exe` 与 `t26_tests.exe` 查看逐组明细，传 `-Benchmark` 时再运行 `pinyin9_bench.exe` 与 `t26_bench.exe`。已构建好只跑测试可加 `-SkipBuild`。

手动：

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
ctest --test-dir build\ucrt64 --output-on-failure
.\build\ucrt64\t26_tests.exe
.\build\ucrt64\t26_bench.exe
python tests\test_t26_cli.py build\ucrt64\t26_cli.exe
```

### 3.2 T26 测试组织

`tests/test_t26.c` 共 13 组、849 项断言：

| 测试组 | 覆盖内容 |
|---|---|
| `version_and_options` | 版本、类别名、错误说明、默认选项（max_candidates=20、beam=24、fuzzy_min_exact=6）、`init(NULL)` 安全 |
| `input_validation` | 数字/下划线/连字符/感叹号拒绝、大小写、空白、65 字母拒绝与 64 字母接受、NULL 参数、纯分隔符按空输入预测、失败时 out 清零 |
| `full_pinyin` | `zhongguo → 中国`、`nihao → 你好`、`woaini → 我爱你`、`jintiantianqihenhao → 今天天气很好`、`zhongguoren → 中国人`；字段完整性、排序单调、去重；`wan` 全拼词优先于简拼解释 |
| `abbreviation_and_mixed` | `zg → 中国`、`nh → 你好`、`zgr → 中国人`、`zguo → 中国`、`zhongg → 中国`、`wsm → 为什么`、`nhm → 你好吗`；`abbreviated=1`、`keys`、`initials` |
| `completion` | `zhonggu → 中国`、`niha → 你好`、`zho → 中`、`zgu → 中国`；关闭补齐与关闭纠错后的精确结果 |
| `boundaries` | `xi'an → 西安` 且不出现“先”；`xian` 同时有“先/西安”；`xi'a → 西安` 混拼；`zh'ongguo` 在禁止补齐/纠错时无候选 |
| `fuzzy` | `zhonhguo → 中国`、`nihap → 你好`、`zhonggup → 中国`；编辑距离与 `keys` 校验、统一罚分排序、`NO_FUZZY`、`FORCE_FUZZY` 不覆盖精确“中国”、纯前缀 `zh` 不触发纠错 |
| `abbreviation_switch` | `NO_ABBREVIATION` 下 `zhongg` 只作为全拼前缀补齐为“中国”，`zg` 无候选，`zhongguo` 仍精确；所有候选 `abbreviated=0` |
| `query_options` | 候选数截断 3 与上限 64、beam=4、未知 flags、错误 `struct_size`、`NO_PREDICTION`、零初始化选项仍可纠错 |
| `prediction_and_context` | 冷启动预测首位“你好”；上屏“你好”后预测首位“吗”并含“世界/朋友”；`ma` 的“吗”得分提高且仍为 EXACT；重置上下文；27 个内置上下文均有有效预测；`NO_PREDICTION` |
| `user_learning` | 反复上屏“妈”提升 `ma` 排序；统计计数；清空恢复；二元学习“你好→中国”排在内置“吗”之前；重置上下文保留学习 |
| `commit_validation_and_stats` | 词条 21,000–25,000、单字 ≥3,400、形态 ≥130,000、节点 ≥150,000；空/超长提交拒绝；255 字节接受；用户词/二元计数；NULL 与幂等释放 |
| `maximum_input_and_separators` | 64 个字母、带空格/撇号分隔的 64 个字母、65 个字母拒绝 |

`tests/test_t26_cli.py`：7 组、37 项黑盒断言，以 `t26_cli.exe` 为唯一待测程序，覆盖全拼/补齐输出格式、简拼/混拼标签、`xi'an` 边界、纠错开关、`--no-abbreviation`/`--no-completion`、非法输入退出码 2、`--help/--version`、空输入预测、交互上屏/连续 `#1`/`r` 重置、`--demo`。

`t26_gui --self-test <log>`（CTest `t26_gui_selftest`）：31 项检查，通过向真实主窗口发送 `WM_LBUTTONDOWN`/`WM_LBUTTONUP` 驱动命中测试，覆盖 26 键点击 `nihao → 你好` 上屏、`ma → 吗` 上下文首位、`zhonggu → 中国` 补齐、退格、撇号边界、清空编码、空编码退格删文本、重置上下文/清空学习、`xi'a → 西安` 混拼、`上屏首选` 按钮插入与直接写 EDIT。

### 3.3 静态分析与未执行的验证

```powershell
gcc -std=c11 -O0 -Iinclude -Isrc -Wall -Wextra -Wpedantic -fanalyzer -c src\t26_engine.c
gcc -std=c11 -O0 -Iinclude -Isrc -Wall -Wextra -Wpedantic -fanalyzer -c src\t26_lexicon.c
gcc -std=c11 -O0 -Iinclude -Isrc -Wall -Wextra -Wpedantic -fanalyzer -c src\t26_utils.c
```

三个命令均无诊断、退出码 0。UCRT64 工具链缺少可链接的 ASan/UBSan 运行时，本次未运行内存消毒器；建议在其它平台补跑 `-fsanitize=address,undefined`。

### 3.4 性能基准

`t26_bench.exe` 输出创建+索引+销毁平均耗时、词库统计与 10 组查询的平均时延（包含分配、补齐/纠错、排序与释放）。本机结果与解读见 [测试报告](TEST_REPORT.md)。设计上的性能要点：候选池哈希去重、指针排序、高置信精确结果跳过模糊搜索、补齐只取子树 top 32、纠错只对 `n ≤ 16` 的完整全拼回退。

## 4. 命令行与图形界面

### 4.1 `t26_cli.exe`

```powershell
$cli = '.\build\ucrt64\t26_cli.exe'
& $cli --query zhongguo --limit 8
& $cli --query zg --limit 6
& $cli --query zhongg --limit 6
& $cli --query zguo --limit 6
& $cli --query zhonggu --limit 6
& $cli --query "xi'an" --limit 6
& $cli --query xian --limit 6
& $cli --query zhonhguo --limit 6
& $cli --query nihap --limit 6
& $cli --query zhongg --no-abbreviation --limit 6
& $cli --query zhonggu --no-completion --no-fuzzy --limit 6
& $cli --query zhonhguo --no-fuzzy --limit 6
& $cli --query zhongguo --force-fuzzy --limit 12
& $cli --demo
& $cli                         # 交互 REPL
```

- 单次查询每行输出：`[序号] 文本 | 拼音: ... | 键: ... | 首字母: ... | 类别`，简拼/混拼追加 `（简拼/混拼）`，纠错追加 `（编辑距离 1）`。
- 退出码：0 成功（无候选也算成功）；2 参数/输入/引擎错误。
- 交互 REPL：输入字母串查询（可含空格/撇号）；`#N` 上屏第 N 个候选并刷新预测；直接回车看预测；`r` 清空上下文与屏幕保留学习；`c` 清空学习与上下文；`h` 帮助；`q` 退出。

### 4.2 `t26_gui.exe`

![t26 界面预览](../images/t26-ui.png)

```powershell
.\build\ucrt64\t26_gui.exe                      # 启动界面
.\build\ucrt64\t26_gui.exe --self-test build\ucrt64\t26_gui_selftest.log
.\build\ucrt64\t26_gui.exe --screenshot docs\images\t26-ui.bmp
```

界面（1280×780 逻辑画布）：左侧原生 EDIT 输入框、当前编码条、候选列表（前 8 个，含中文、拼音、补全键、`简拼/混拼` 提示与 `精确/智能补齐/纠错/下一词预测` 标签）；右侧 QWERTY 三行字母键 + `'` 分隔键 + `退格` 键 + `上屏首选` 按钮 + 输入提示；顶部 `重置上下文` / `清空学习`。

- 点击字母键向编码追加小写字母；`'` 键插入音节边界提示（空编码或连续时不重复）；`退格` 先删编码末位，编码为空时删 EDIT 选中内容或前一个字符；`上屏首选` 或 EDIT 内 `Enter` 提交第 1 个候选；点击候选行提交对应候选。
- 主窗口获得焦点时也可用键盘字母、撇号、退格、Enter、Esc 操作。
- 绘制统一在 1280×780 逻辑画布完成后 `StretchBlt` 到客户区，原生 EDIT 按客户区像素定位，DPI 缩放对齐；实现方式与 `pinyin9_gui` 相同。
- `--self-test` 隐藏窗口运行，31 项检查；`--screenshot` 离屏渲染生成预览 BMP，不截取桌面。预览图 `docs/images/t26-ui.png` 由本命令生成 BMP 后转 PNG，展示“已上屏你好 + 输入 zhonggu”的补齐状态。

## 5. 词库与形态数据

T26 与 T9 共用 `data/lexicon.tsv`（由 `tools/build_lexicon.py` 生成）和 `src/lexicon_embed.inc`。词库来源、清洗规则、哈希与重新生成方法见 `data/SOURCES.md`。修改人工词条 `data/curated.tsv` 后运行：

```powershell
& 'C:\Users\<用户名>\AppData\Local\Programs\Python\Python314\python.exe' tools\build_lexicon.py --download
# 或 --source <已有 complete.json>
```

然后重新构建；T26 的形态与索引在 `t26_create` 时从内嵌 TSV 重新生成，无需额外数据文件。

**T26 相关的词条注意事项**

- 人工词条格式 `汉字<TAB>无调小写拼音<TAB>正权重`；拼音用空格分隔音节，`ü` 写作 `v`（如 `lv`、`nv`）。
- T26 会把每个音节分别取全拼或首字母，因此每个词条最多 8 个音节；单字拼音也按一个音节处理。脚本只校验格式与一级字表白名单，读音正确性需人工核对。
- 多音字按“同文本不同拼音”并存；预测时为每个词选择 `base_score` 最高的读音，输入时则任一读音的形态都可能命中。
- 简拼高频词（如“你好”“你好吗”“中国人”）的权重在 `data/curated.tsv` 中人工提升；新增同类高频简拼词时可直接提高权重。
- 修改 `T26_ABBREV_PENALTY`（2.6）或补齐罚分会影响排序；修改后必须重跑 `t26_tests.exe`、`test_t26_cli.py` 并更新文档。

## 6. 扩展引擎

### 6.1 参数位置

`src/t26_internal.h` 顶部：

| 宏 | 当前值 | 作用 |
|---|---:|---|
| `T26_MAX_FORM_LETTERS` | 64 | 单个形态字母缓冲上限 |
| `T26_ABBREV_PENALTY` | 2.6 | 使用简拼音节的固定罚分 |
| `T26_COMPLETION_PENALTY_BASE` | 1.2 | 补齐基础罚分 |
| `T26_COMPLETION_PENALTY_LETTER` | 0.45 | 每缺一个字母的罚分 |
| `T26_COMPLETION_PENALTY_SYLLABLE` | 2.0 | 每个尚未开始的完整音节的罚分 |
| `T26_FUZZY_SCORE_PENALTY` | 2.5 | 纠错候选统一罚分 |
| `T26_FUZZY_CONFIDENT_EXACT_SCORE` | −22.0 | 高置信精确结果闸门 |
| `T26_FUZZY_VERY_WEAK_SCORE` | −26.0 | 即使精确数达到阈值也继续纠错的“很弱”阈值 |
| `T26_FUZZY_FULL_EXACT_FLOOR` | −32.0 | 最佳非简拼精确结果必须低于它才纠错 |
| `T26_FUZZY_MAX_LETTERS` | 16 | 纠错允许的最大字母数 |

`src/t26_lexicon.c` 顶部：`T26_EXACT_PER_NODE`（64）、`T26_SUBTREE_PER_NODE`（32）、`T26_MAX_SYLLABLES`（8）、`T26_MAX_LOCAL_FORMS`（256）。`src/t26_engine.c` 顶部：默认候选数/beam/模糊阈值、内置下一词加分、用户词频步长与上限、哈希池上限等。修改这些值会影响排序、召回与时延，需同步更新测试与文档。

### 6.2 增加新的输入形态（例如双拼）

1. 在 `t26_form_t` 增加形态类型/方案字段，或在 `t26_parse_entries` 为词条生成额外的双拼形态（`letters`、`boundary_mask`、`abbreviated` 语义需扩展）。
2. 更新 `t26_search_core` 的过滤条件（如新增 flag 控制只查某方案），并在 `t26_candidate_t` 增加 `scheme` 字段。
3. 更新测试、基准与文档；保持既有形态的排序兼容。

### 6.3 添加公开 API

在 `include/t26.h` 追加声明与必要字段并写明参数/所有权/错误码；在 `src/t26_engine.c` 或 `t26_utils.c` 实现；在 `tests/test_t26.c` 增加正常/边界/NULL 测试；同步 `docs/t26/API.md`、`DESIGN.md` 与 `README.md`。新增 flag 需同时更新 `T26_KNOWN_FLAGS` 掩码。

### 6.4 修改内置规则

`src/t26_engine.c` 的 `T26_NEXT_RULES` 与 `T26_STARTERS`。规则里的预测词必须存在于词库（否则预测构造时跳过，不会崩溃）；新增词优先加入 `data/curated.tsv`。修改后跑 `prediction_and_context` 与 `user_learning`。

## 7. 编码约定

- C11、无编译器扩展；头文件 `<stdint.h>`/`<stdbool.h>`/`<math.h>`/`<stdlib.h>`/`<string.h>`。
- 公开 API 前缀 `t26_`/`T26_`；内部符号 `t26_`（静态函数）。候选固定缓冲上限见 `T26_TEXT_CAP`（256）、`T26_PINYIN_CAP`（512）、`T26_KEYS_CAP`（128）、`T26_INITIALS_CAP`（128）。
- 所有分配检查 NULL；查询错误路径释放层缓冲、候选池与指针数组；写入前比较容量。
- 查询路径不打印、不读环境变量、不写全局变量；CLI/GUI 才负责输出。
- 源文件 UTF‑8；MSVC 用户建议加 `/utf-8`（当前仅在 UCRT64 GCC 验证）。

## 8. 常见问题

| 现象 | 处理 |
|---|---|
| `t26_create` 返回 NULL | 确认内嵌词库已重新生成（`tools/build_lexicon.py --check`），且每条词拼音合法、音节数 ≤ 8、全拼码 ≤ 64；内存不足也会返回 NULL |
| `t26_cli` 报 `invalid letter` | 输入只接受 a–z 字母、空白和撇号；数字/下划线/连字符会报错，这是预期校验 |
| `xi'an` 没有“先” | 撇号是硬音节边界，要求在此处开始新音节；“先”是单音节 `xian`，不满足。去掉撇号输入 `xian` 即可 |
| `zg` 在 `--no-abbreviation` 下无候选 | 关闭简拼/混拼后只接受完整全拼形态；`zg` 不是任何完整全拼 |
| `zhongg` 在 `--no-abbreviation` 下变成补齐 | `zhongg` 是 `zhongguo`/`zhonggong` 等全拼形态的前缀，关闭简拼后按前缀补齐处理 |
| 简拼首选不是想要的词 | 简拼歧义天然大；可改用全拼或混拼，或通过上屏学习提升词频；也可在 `data/curated.tsv` 调高该词权重 |
| 长误键不纠错 | 纠错仅对 ≤16 字母且无高质量精确/补齐的输入生效；可用 `T26_QUERY_FORCE_FUZZY` 强制（仍受 16 字母限制） |
| 创建耗时约 100ms、内存占用较高 | 来自 133,446 个形态的生成与 189,960 个 Trie 节点索引；这是全键盘多形态的取舍。可将 `t26_create` 放在后台线程或应用启动阶段（本库只读查询可并发） |

## 9. 发布检查清单

1. `tools/build_lexicon.py --check` 通过，`data/lexicon.tsv` 与 `src/lexicon_embed.inc` 同步。
2. `scripts\build_ucrt64.ps1 -Clean -RunTests` 从干净目录构建成功、零编译器告警。
3. `ctest --test-dir build\ucrt64 --output-on-failure` 6/6 通过；`t26_tests.exe` 0 failure、`test_t26_cli.py` 0 failure、`t26_gui --self-test` 0 failure。
4. 手工跑 `t26_cli --demo`、`--query zhongguo`、`--query zhonggu`、`--query zg`、`--query zhongg`、`--query "xi'an"`、`--query zhonhguo`；启动 `t26_gui.exe` 点击字母键与候选。
5. 更新 `docs/t26/TEST_REPORT.md` 的环境、断言数、基准与日期；若词库变化，同步 `data/SOURCES.md` 与根 README 的统计数字。
6. 核对 `include/t26.h`、`docs/t26/API.md` 与实现一致；保留 `LICENSE`、`LICENSES/pinyin-pro-data-MIT.txt` 与 `THIRD_PARTY_NOTICES.md`。
