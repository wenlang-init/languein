# pinyin9 开发文档

面向需要构建、测试、修改词库或扩展引擎的开发者。接口调用细节见 `docs/API.md`，算法背景见 `docs/DESIGN.md`。

## 1. 开发环境

本机验证环境（Windows 11 x64）：

| 工具 | 路径/版本 |
|---|---|
| 终端 | PowerShell 7.7.1 |
| 编译器 | `C:\msys64\ucrt64\bin\gcc.exe`，GCC 16.2.0（Rev6，MSYS2 project） |
| CMake | `C:\msys64\ucrt64\bin\cmake.exe`，4.4.5 |
| Ninja | `C:\msys64\ucrt64\bin\ninja.exe`，1.13.2 |
| CTest | `C:\msys64\ucrt64\bin\ctest.exe` |
| Python（仅集成测试与词库生成工具） | 3.14.0 |

项目源码是标准 C11；引擎库本身不依赖 Windows API、Python 或网络。Windows 专属代码仅在 CLI 设置控制台 UTF‑8 输出页时使用 `<windows.h>`。

> 关键点：本机系统 PATH 里默认没有 UCRT64 的 `gcc/cmake/ninja`。构建脚本会把 `C:\msys64\ucrt64\bin` 放到当前进程 PATH 最前，并显式把 GCC/Ninja 路径传给 CMake，避免误用其它 MSYS2 环境或 MSVC。

## 2. 构建

### 2.1 推荐：一键脚本

在项目根目录执行：

```powershell
.\scripts\build_ucrt64.ps1 -RunTests
```

脚本行为：

- 只使用 `C:\msys64\ucrt64` 下的工具；缺失时立即报错。
- 以 Ninja 生成器、Release 模式配置到 `build\ucrt64`。
- 编译静态库 `pinyin9` 以及 `pinyin9_cli`、`pinyin9_quickstart`、`pinyin9_tests`、`pinyin9_bench`；在 Windows 上还会编译 `pinyin9_gui`。
- 传 `-RunTests` 时再执行 CTest。
- 可用 `-BuildType Debug` 切换构建类型；`-Clean` 只删除项目 `build\` 下的目录（带有路径安全检查）。

构建产物：

| 产物 | 用途 |
|---|---|
| `build\ucrt64\libpinyin9.a` | 静态库，宿主程序链接 |
| `build\ucrt64\pinyin9_cli.exe` | 单次查询 / 交互 REPL / 演示 |
| `build\ucrt64\pinyin9_quickstart.exe` | `examples/quickstart.c` 编译的最小 API 示例 |
| `build\ucrt64\pinyin9_gui.exe` | 原生 Win32 图形演示程序（输入框、九键、候选区、GUI 自测） |
| `build\ucrt64\pinyin9_tests.exe` | C 单元测试，可直接运行查看每项检查 |
| `build\ucrt64\pinyin9_bench.exe` | 基准程序，非 CTest 常规测试 |

### 2.2 手动 CMake 命令

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build\ucrt64 -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe `
  -DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe
cmake --build build\ucrt64 --parallel
```

CMake 最低版本 3.20。库默认是静态库；`BUILD_SHARED_LIBS=ON` 在当前工程未配置 Windows 导出宏，不作为受支持用法。

### 2.3 不通过 CMake 直接编译

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
gcc -std=c11 -O2 -Iinclude -Isrc `
  src/pinyin9_engine.c src/pinyin9_lexicon.c src/pinyin9_utils.c `
  src/main.c -o pinyin9_cli_direct.exe
```

库代码含的一次性内嵌词库在 `src/lexicon_embed.inc`，由 `src/pinyin9_lexicon.c` 包含，因此编译库时必须把 `src` 加入头文件搜索路径（`-Isrc`），或直接编译这三个 `.c` 文件。

## 3. 测试与验证

### 3.1 一条命令跑完

```powershell
.\scripts\test_ucrt64.ps1 -Benchmark
```

它先调用构建脚本，再运行 `ctest --output-on-failure`，随后直接运行 `pinyin9_tests.exe`（显示每个测试组）与 `pinyin9_bench.exe`（传 `-Benchmark` 时）。如果已构建好只跑测试，可以加 `-SkipBuild`。

手动：

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
ctest --test-dir build\ucrt64 --output-on-failure
.\build\ucrt64\pinyin9_tests.exe
.\build\ucrt64\pinyin9_bench.exe
```

CTest 注册三个测试：

1. `unit`：`pinyin9_tests.exe`（纯 C，直接链接静态库）。
2. `cli_integration`：`tests/test_cli.py` 以 `pinyin9_cli.exe` 为唯一待测程序做黑盒断言；若配置时找不到 Python 3，CMake 会跳过这个 CTest 注册。也可手动运行：

   ```powershell
   python tests\test_cli.py build\ucrt64\pinyin9_cli.exe
   ```

3. `gui_selftest`（仅 Windows）：通过 `tests/run_gui_selftest.cmake` 运行 `pinyin9_gui.exe --self-test <log>`，窗口保持隐藏，不抢焦点；脚本在失败时把完整日志输出到 CTest。手动运行：

   ```powershell
   .\build\ucrt64\pinyin9_gui.exe --self-test build\ucrt64\gui_selftest.log
   Get-Content build\ucrt64\gui_selftest.log
   ```

### 3.2 测试组织

| 测试组 | 覆盖内容 |
|---|---|
| `version_and_mapping` | 版本、类别名、字母键位边界、大小写、u/v、拼音→数字、非法字符、缓冲区不足与零容量 |
| `input_validation` | 非法数字/字母、分隔符、空输入预测、65 位拒绝、64 位接受、空指针、失败时 out 清零 |
| `exact_and_sentence` | “中国”“是”“的”“你好”、整句“我爱你/今天天气很好/我想你”、字段完整性、排序单调、去重 |
| `ambiguity_and_ngram_composition` | `9426` 同时得到“先”和“西安”；未收录搭配仍可组合 |
| `completion` | `9466` 补齐“中/中国”；`94` 补齐“想/下”；关闭补齐只留完整匹配 |
| `fuzzy_fallback` | 错键 `64427→你好`、多键 `644267→你好`、多键+错键 `6442667→你好吗`；NO_FUZZY、FORCE_FUZZY；编辑距离与距离字段；不会覆盖精确“你好” |
| `query_options_and_limits` | 默认选项、候选数截断 3/上限 64、beam=4、未知 flags、错误 struct_size、NO_PREDICTION、零初始化选项 |
| `prediction_and_context` | 冷启动推荐、上屏“你好”后预测首位“吗”、`62` 上下文排名变化、重置上下文、27 个内置上下文均产生有效预测 |
| `user_learning` | 反复上屏“吗”把它提升到冷启动 `62` 首位；二元学习“你好→中国”排到内置“吗”之前；统计计数；清空恢复冷启动 |
| `commit_validation_and_stats` | 词库统计范围、空/超长提交拒绝、255 字节接受、用户词与二元计数、NULL 处理、释放幂等 |
| `maximum_input_and_separators` | 64 位输入、带空格/撇号分隔的 64 位、末位替换仍成功 |

CLI 集成测试（`tests/test_cli.py`）覆盖补齐输出格式、整句、纠错开关、空输入推荐、无效参数退出码、冷启动 vs 上下文交互、连续 `#1` 上屏、`r` 重置、`--demo`、`--help/--version`。

GUI 自测（`gui_selftest`）有 27 项检查，通过向主窗口发送 `WM_LBUTTONDOWN` / `WM_LBUTTONUP` 驱动真实命中测试：九键点击 `64426 → 你好`、候选上屏、上下文把 `62` 的首选提升为“吗”、再上屏得到“你好吗”、`9466 → 中/中国` 补齐、退格、分隔键、清空编码、编码为空时退格删输入框末字、重置上下文保留学习、清空学习恢复冷启动、EDIT 直接写入文本。

### 3.3 Sanitizer 与静态检查说明

- 本机 UCRT64 工具链没有提供可链接的 `libasan`/`libubsan` 运行时（`gcc -print-file-name=libasan.dll` 仅回显名称，目录中没有对应 DLL），因此没有声称通过 ASan/UBSan。
- 已使用 `-Wall -Wextra -Wpedantic -Wshadow -Wconversion` 编译库，并可在其它平台用 `-fsanitize=address,undefined` 做补充验证（这是建议的后续验证，不是本报告已完成的项）。
- 仍建议在修改指针/分配逻辑后运行一次内存检查器（Linux 上位机或带 sanitizer 运行时的编译器）。

### 3.4 性能基准

运行 `build\ucrt64\pinyin9_bench.exe` 会打印创建/销毁平均耗时、词库统计与一组查询的平均延迟。查询计时包含分配、补齐/纠错、排序与释放。因为使用真实墙钟且迭代次数少，结果随机器负载波动，仅作量级参考。设计上的性能要点：

- 候选池按 `text` 哈希去重，不再线性扫描候选数组；
- 排序使用指针数组 `qsort`，不搬移约 900 字节的候选结构体；
- 高置信精确结果会跳过模糊邻居枚举；
- 补齐候选只来自尾部子树 top 32，不遍历整个子树；
- 纠错是回退路径；最坏的长输入误拼会枚举最多 512 个邻居，时延明显上升，这是已知取舍。

## 4. CLI 使用与开发调试

### 4.1 单次查询

```powershell
$cli = '.\build\ucrt64\pinyin9_cli.exe'
& $cli --query 9466 --limit 8
& $cli --query 9426 --limit 64
& $cli --query 64427 --limit 5
& $cli --query 64426 --limit 20 --force-fuzzy
& $cli --query 9466 --limit 32 --no-completion
& $cli --query '' --limit 5
& $cli --demo
```

- `--query` 模式退出码：0 表示查询成功（没有候选也算成功），2 表示参数/输入/引擎错误。
- 查询模式下每个候选打印 `[序号] 文本 | 拼音 | 数字 | 类别`。

### 4.2 交互 REPL

直接运行 `pinyin9_cli.exe`（可带 `--limit` 等选项）：

```text
九宫格> 64426
  候选（输入 64426；#序号上屏）：
  [1] 你好  | 拼音: ni hao | 数字: 64426 | 精确
  ...
九宫格> #1
已上屏：你好
当前文本：你好
  下一词推荐（#序号可上屏，再按一次可连续选择）：
  [1] 吗  | 拼音: ma | 数字: 62 | 下一词预测
九宫格> #1
当前文本：你好吗
```

命令：

| 输入 | 行为 |
|---|---|
| 2–9 数字串（可含空格/撇号） | 查询，保存候选列表供 `#N` 使用 |
| `#N` | 上屏第 N 个候选，调用 `pinyin9_commit`，刷新屏幕与预测 |
| 空行 | 显示下一词预测 / 起始推荐 |
| `r` | `reset_context` 并清空当前屏幕文本，保留用户学习 |
| `c` | `clear_user_model`、清空上下文与屏幕，恢复冷启动 |
| `h` / `?` | 交互帮助 |
| `q` / `quit` / `exit` | 退出 |

交互屏幕文本上限 4096 字节；满时提示先 `r` 重置。CLI 在 Windows 上使用 `SetConsoleOutputCP(CP_UTF8)`，所以 Windows Terminal/PowerShell 7 中中文正常；重定向到文件时输出也是 UTF‑8。

### 4.3 调试建议

1. 先用 `--query` 的单条输出和 `--no-completion`/`--no-fuzzy` 拆分问题：是词条没收录、补齐排序、纠错阈值还是上下文加分。
2. 修改排序后优先跑 `pinyin9_tests.exe` 的 `completion`、`fuzzy_fallback`、`prediction_and_context`、`user_learning` 四组。
3. 性能改动后用基准对同一输入比较；注意基准有噪声，重复运行取中位数。
4. 词库调整后先跑 `build_lexicon.py --check`，再做完整 CTest；`data/lexicon.tsv` 与 `src/lexicon_embed.inc` 必须同步。

### 4.4 图形界面演示程序（pinyin9_gui）

![pinyin9 GUI 预览](images/ui-demo.png)

启动：

```powershell
.\build\ucrt64\pinyin9_gui.exe
```

界面分三块：左侧是原生单行 EDIT 输入框、当前编码条和候选列表；右侧是 1–9 数字键与 `退格 / 0 分隔 / 上屏` 底行；顶部有 `重置上下文` 与 `清空学习`。2–9 输入数字，1/0 插入分隔符（引擎忽略），候选按 `精确 / 智能补齐 / 纠错 / 下一词预测` 彩色标签展示，右上角显示候选总数与本次查询耗时。

实现要点（`examples/gui_demo.c`）：

- 只通过 `include/pinyin9.h` 调用引擎，不访问内部结构；词库与用户模型都来自 `pinyin9_t`。
- 绘制统一在 1080×760 逻辑画布（内存位图）完成，再按实际客户区 `StretchBlt` 到窗口；原生 EDIT 子窗口按 `GetClientRect` 的像素尺寸定位，因此 125%/150% DPI 下仍对齐。界面字体使用系统自带 Microsoft YaHei UI、Segoe UI、Consolas。
- 鼠标命中在逻辑坐标中进行；`ui_hit_test` 统一处理九键、候选行、顶部按钮、清空文本/编码。悬停高亮与手型光标由 `WM_MOUSEMOVE` / `WM_SETCURSOR` 驱动。
- 输入框使用 `SetWindowSubclass` 子类化：`Enter` 提交首选、`Esc` 清空编码；主窗口获得焦点时也接受数字键、退格、Enter、Esc。
- 状态完全由 `UiApp` 持有；`ui_refresh_query` 调用引擎并缓存前 8 个候选的宽字符版本；上屏时复制选中文本为 UTF‑8 后调用 `pinyin9_commit`，再插入 EDIT、清空编码并刷新预测。
- `--self-test <log>`：隐藏窗口、定时触发 `ui_selftest_run`，向主窗口发送真实 `WM_LBUTTONDOWN/UP` 驱动命中测试并检查引擎状态、EDIT 文本、用户模型与候选类别；结束时写日志并自动退出。
- `--screenshot <bmp>`：离屏调用同一套绘制函数并叠加输入框文本，写出 24 位 BMP（不读取或截取桌面）。本页预览图即由它生成后转成 PNG。

修改界面后：

1. 重新构建 `pinyin9_gui` 并运行 CTest 的 `gui_selftest`。
2. 如需增加 UI 检查，在 `ui_selftest_run` 中按“发送点击 → 检查 `app.code` / `app.cands` / EDIT 文本 / `app.stats`”模式追加，并同步更新本文件与 `docs/TEST_REPORT.md` 的检查数。
3. 需要更新文档预览时，运行 `--screenshot docs\images\ui-demo.bmp`，用 Pillow 等工具转成 PNG 覆盖 `docs/images/ui-demo.png`（本仓库 PNG 为 1080×760）。

注意：`pinyin9_gui` 只在 `WIN32` 下构建；它是原生 Win32 演示程序，不引入 Qt/WebView 等第三方依赖。自绘区域在非 100% DPI 下采用逻辑画布缩放，文字清晰度会略低于原生 EDIT。

## 5. 修改词库

### 5.1 添加人工词条

编辑 `data/curated.tsv`：每行 `汉字<TAB>无调小写拼音<TAB>正权重`，`#` 开头为注释。例如：

```text
鸿蒙系统	hong meng xi tong	2.0e-9
行	hang	2.5e-8
```

要求：

- 汉字都在 `data/char_whitelist_l1.txt` 的一级字表内（脚本会拒绝越界的人工词条）；
- 拼音只能是小写 ASCII 字母与单个空格；`ü` 写 `v`；
- 每个汉字的拼音音节需自己核对；脚本只验证字符集、文本/拼音/权重格式，不会自动判断多音字读音是否正确；
- `(text, pinyin)` 已存在时权重取 `max`，不存在则新增；同文本不同拼音可并存（多音字）。

修改后运行（需要 `complete.json`，可用 `--download` 从固定版本 URL 获取）：

```powershell
& 'C:\Users\<用户名>\AppData\Local\Programs\Python\Python314\python.exe' tools\build_lexicon.py --download
# 或 --source <已有 complete.json>
```

然后重新构建并测试。统计值变化时可调整 `tests/test_pinyin9.c` 中 `test_commit_validation_and_stats` 的范围断言（当前为 20,000–25,000 词条、单字 ≥3,400）。

### 5.2 修改选词配额或清洗规则

`tools/build_lexicon.py` 顶部的 `LENGTH_CAPS`、`MAX_DIGITS` 定义在文件上部；白名单路径、上游 URL、下载包 SHA-256 也都是常量。修改规则后需同步更新 `data/SOURCES.md` 的统计、哈希和 `docs/TEST_REPORT.md` 结果。

若只需要检查生成物是否最新：

```powershell
python tools\build_lexicon.py --source D:\data\complete.json --check
```

`--check` 只读、不写文件，有差异时退出码 1。

## 6. 扩展引擎

### 6.1 调整排序/补齐/纠错参数

参数集中在 `src/pinyin9_engine.c` 顶部：

| 宏 | 当前值 | 作用 |
|---|---|---|
| `PY9_DEFAULT_MAX_CANDIDATES` | 20 | 默认返回候选数（CLI 默认 10） |
| `PY9_DEFAULT_BEAM_WIDTH` | 24 | 默认 DP 层宽，可被选项 4–64 覆盖 |
| `PY9_DEFAULT_FUZZY_MIN_EXACT` | 6 | 精确数阈值 |
| `PY9_FUZZY_BEAM_WIDTH` | 8 | 每个纠错邻居使用的较窄 beam |
| `PY9_COMPLETION_PENALTY_BASE/DIGIT` | 1.2 / 0.6 | 补齐基础/每缺一位的罚分 |
| `PY9_FUZZY_SCORE_PENALTY` | 2.5 | 纠错候选统一罚分 |
| `PY9_FUZZY_CONFIDENT_EXACT_SCORE` | −22.0 | 高置信精确结果闸门 |
| `PY9_BUILTIN_NEXT_BONUS/STEP` | 2.2 / 0.15 | 内置下一词加分规则 |
| `PY9_UNIGRAM_BOOST_STEP/MAX` | 0.8 / 4.0 | 每次上屏的用户词频增量与上限 |
| `PY9_UNIGRAM_SCORE_WEIGHT` | 0.6 | 用户词频对候选的加分系数 |
| `PY9_BIGRAM_SCORE_WEIGHT` | 1.2 | 用户二元对的加分系数 |

`PY9_EXACT_PER_NODE`（64）与 `PY9_SUBTREE_PER_NODE`（32）在 `src/pinyin9_lexicon.c`。修改这些值会影响排序、召回与时延，必须同步更新测试与文档，并重新评估基准。

### 6.2 修改内置下一词规则/起始推荐

在 `src/pinyin9_engine.c` 的 `PY9_NEXT_RULES` 与 `PY9_STARTERS` 中维护。规则里的预测词必须能在词库中找到（否则 `py9_add_prediction` 会跳过它，不会崩溃）；新增词优先通过 `data/curated.tsv` 加入。修改后跑 `prediction_and_context` 与 `user_learning`。

### 6.3 添加公开 API

步骤：

1. 在 `include/pinyin9.h` 增加声明、必要的枚举/结构体字段，并写明参数、所有权与错误码；枚举值和已有结构体布局应保持兼容（新字段只追加，`struct_size` 用于选项扩展检查）。
2. 在 `src/pinyin9_engine.c` 或 `pinyin9_utils.c` 实现；内部辅助函数保持 `static`；错误时清零输出并释放临时内存。
3. 在 `tests/test_pinyin9.c` 增加正常、边界、NULL/非法参数测试；若修改 CLI 行为，同步 `tests/test_cli.py`。
4. 更新 `docs/API.md`、`README.md` 的示例/特性摘要与 `docs/DESIGN.md` 的所有权说明。
5. 重新跑 `scripts\test_ucrt64.ps1 -Benchmark` 并记录结果。

新增查询标志时，需要同时更新 `PY9_KNOWN_FLAGS` 掩码、`pinyin9_query_flag_t`、`docs/API.md` 与未知标志测试。

### 6.4 扩展词库为动态可加载

当前 `py9_build_lexicon` 假设词库只读且内嵌。若需运行时加载：建议把词库/索引从 `pinyin9_t` 拆成带引用计数的只读共享对象，动态添加词条时在写锁下重建索引；查询只增不减会改变 `exact`/`subtree` 排序和 64/32 截断语义，需要重新设计容量并更新“实例并发模型”文档。

## 7. 编码约定

- 语言级别 C11，无编译器扩展；标准头文件 `<stdint.h>`/`<stdbool.h>`/`<math.h>`/`<stdlib.h>`/`<string.h>`。
- 公开 API 用 `pinyin9_` 前缀，返回 `pinyin9_error_t`（0 成功、负数失败），指针失败返回 `NULL` / -1；候选类别用 `PY9_CAND_*`。
- 内部符号用 `py9_` 前缀；不对外暴露 `py9_entry_t`/`py9_node_t`。
- 所有分配都要检查 `NULL`；`pinyin9_create` 任一失败路径释放已分配资源；查询错误路径释放局部候选池、层缓冲与顺序数组。
- 字符串长度以 `strlen` 与显式字节长度计算；写入前与容量常量比较（`PY9_TEXT_CAP` 等）；不使用未检查的 `strcpy/strcat/sprintf`。
- 引擎查询路径不打印任何内容、不读取环境变量、不写全局变量；CLI 才负责输出。
- 增加中文注释时使用 UTF‑8；源文件为 UTF‑8。MSVC 注意事项：源/执行字符集设置未在项目中强测，建议 MSVC 用户加 `/utf-8`；当前只在 UCRT64 GCC 上验证。
- 保持 `src/lexicon_embed.inc` 由脚本生成，不手改生成文件；变更 `data/` 与生成器后必须重新生成两者。

## 8. 常见问题

| 现象 | 处理 |
|---|---|
| `cmake` 不是预期版本或找不到 `gcc` | 用 `scripts\build_ucrt64.ps1`，或先把 `C:\msys64\ucrt64\bin` 放到 PATH 最前并显式传 `CMAKE_C_COMPILER`/`CMAKE_MAKE_PROGRAM` |
| CTest 只有 `unit` 没有 `cli_integration` | 配置时未找到 Python 3；确认 Python 在 PATH 或传 `-DPython3_EXECUTABLE=...` 后重新配置 |
| PowerShell 里输出中文乱码 | 使用 Windows Terminal，或执行 `[Console]::OutputEncoding = [System.Text.Encoding]::UTF8`；CLI 已主动设置 UTF‑8 代码页 |
| 重新生成词库时下载很慢 | 网络访问官方 npm registry 慢，可改用已解压 `--source`，或使用镜像 `https://registry.npmmirror.com/@pinyin-pro/data/-/data-1.3.1.tgz`（同一 SHA‑256 已核对） |
| 修改测试/词库后 `pinyin9_create` 返回 NULL | 先确认 `src/lexicon_embed.inc` 与 `data/lexicon.tsv` 已一起重新生成；生成器格式错误会拒绝写出非法行 |
| 输入 `0`/`1` 报错 | 九宫格拼音只使用 2–9；这是预期校验 |
| 生僻字或整句不够理想 | 默认词库受一级字表与词条配额约束；可在 `data/curated.tsv` 加词/短句并重新生成，或作为后续模型改进 |


## 9. 发布检查清单

1. `data/lexicon.tsv` 与 `src/lexicon_embed.inc` 由同一版 `curated.tsv` 生成，`--check` 通过。
2. `scripts\build_ucrt64.ps1 -Clean -RunTests` 从干净目录可构建成功、零编译器告警。
3. `ctest --test-dir build\ucrt64 --output-on-failure` 全部通过；直接运行单元测试显示 0 failure。
4. 手工跑 `--demo`、`--query 9466`、`--query 64427`、交互 `64426 → #1 → #1 → q`；启动 `pinyin9_gui.exe` 手工点击 `64426 → 你好` 并继续输入 `9466`，或运行 `pinyin9_gui.exe --self-test build\ucrt64\gui_selftest.log` 查看 27 项检查。
5. 更新 `docs/TEST_REPORT.md` 中的环境、断言数、基准与本机日期。
6. 检查公开头文件、API 文档与实现签名一致；`README.md` 的统计数与 `pinyin9_get_stats` 一致。
7. 保留 `LICENSE`、`LICENSES/pinyin-pro-data-MIT.txt` 与 `THIRD_PARTY_NOTICES.md`；确认 `docs/images/ui-demo.png` 与当前界面一致。
