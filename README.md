# pinyin9 / t26 / hwr / asr — 输入引擎、softkbd 虚拟软键盘与 SAPI 朗读

本项目包含四个离线 C11 中文输入引擎、一个统一的**虚拟软键盘窗口（softkbd）**以及**文字转语音输出库（tts）**。前两个引擎共用同一份词库、输入模型相互独立；后两个分别是手写单字识别与语音输入引擎，识别核心采用开源第三方模型/库：

- **pinyin9（T9 九宫格）**：数字键 2–9，一键多字母，按数字串检索；本文档主体。
- **t26（T26 全键盘 / 26 键 QWERTY）**：a–z 字母直接输入，支持全拼、简拼（`zg → 中国`）、混拼（`zhongg → 中国`）、音节边界（`xi'an → 西安`）、前缀智能补齐、纠错、预测与学习；见下文 [T26 全键盘引擎](#t26-全键盘引擎26-键-qwerty) 与 [docs/t26/](docs/t26/)。
- **hwr 2.0（离线手写单字识别）**：鼠标或触控笔逐笔书写单个汉字，识别核心为开源第三方 **PP-OCRv6 small** 模型（Apache-2.0）+ **ONNX Runtime**（MIT），完全本地离线推理，不要求笔顺；见下文 [手写输入引擎（hwr）](#手写输入引擎hwr) 与 [docs/hwr/](docs/hwr/)。
- **asr 1.0（离线语音输入）**：麦克风或 WAV 语音转简体中文文本，识别核心为开源第三方 **whisper.cpp v1.9.6**（MIT）+ **Whisper small q5_1** ggml 模型（MIT），本地 CPU 推理、无需联网；见下文 [语音输入引擎（asr）](#语音输入引擎asr) 与 [docs/asr/](docs/asr/)。
- **softkbd 1.0（虚拟软键盘）+ tts 1.0（文字转语音）**：把九宫格、26 键、手写、语音四种输入方式集成到同一个 1200×880 软键盘窗口，共享可编辑文本区；新增**朗读文本 / 停止朗读**（Windows SAPI 5 系统语音，支持异步朗读与导出 WAV）。见下文 [虚拟软键盘与文字朗读（softkbd + tts）](#虚拟软键盘与文字朗读softkbd--tts) 与 [docs/softkbd/](docs/softkbd/)。

`pinyin9` 是一个用 **C11** 实现的离线九宫格拼音输入引擎：把手机键盘上的数字序列（`2-9`）转换为中文候选，提供整音节/整词**智能补齐**、单次编辑**纠错**、上下文**下一词预测**与**用户自适应排序**，并暴露稳定、可嵌入的 C API。词库编译进静态库，运行时不需要网络或外部数据文件。

```text
数字键位： 2=abc  3=def  4=ghi  5=jkl  6=mno  7=pqrs  8=tuv  9=wxyz
输入 9466       → 中 / 中国 / 种 / 重要 …        （zhong 的音节/整词补齐）
输入 9426       → 小 / 笑 / 先 / … / 西安      （同音、不同切分）
输入 64427      → 你好 …                        （把最后一键 7 纠回 6）
上屏“你好”后 62 → 吗（首位）、那 …             （下一词上下文加分）
```

## 特性

- **九宫格映射**：标准 2–9 键位；`u`、`v` 都映射到 8，`ü` 在词库中记作 `v`。
- **智能补齐**：输入尾部不必落在完整音节上。`9466` 可以补成 `zhong`（中）、也可以补成 `zhongguo`（中国）；允许以词为单位整体补全，并带补全罚分与精确结果同场排序。
- **精确与组句并存**：词典词优先；词库未收录的句子由单字/词条按 Viterbi 式分层 DP 组合得到。
- **纠错回退**：没有高置信精确结果时，对输入做一次增/删/改（编辑距离 1）找回候选，例如 `64427 → 你好`、`644267 → 你好`。
- **上下文与学习**：内置少量下一词规则；`pinyin9_commit` 会累计用户词频与二元词对，下一次输入与空输入预测都会随使用变化。
- **零全局状态**：每个 `pinyin9_t` 实例独立；只读查询可并发调用。
- **离线自包含**：21,669 条内嵌词条（3,510 单字、18,159 多字词）编译进静态库，无运行时文件或进程依赖。
- **原生图形界面**：`pinyin9_gui.exe` 提供输入框、九键键盘、候选列表、补齐/纠错/预测标签、上下文与学习控制，适合手工演示和 UI 回归测试。
- **统一虚拟软键盘与文字朗读**：`softkbd.exe` 在一个窗口中集成九宫格、26 键、手写、语音四种输入，共享文本输入区；新增 `tts` 库通过 Windows SAPI 5 把文字朗读出来（朗读/停止/WAV 导出），让输入闭环到输出。
- **完整交付**：公开 API、交互/单次/演示 CLI、原生 Win32 图形演示、可重复的 UCRT64 构建脚本、C 单元测试、CLI 黑盒测试、GUI 自测、基准程序和完整文档。

## 快速开始（Windows + UCRT64）

### 从 GitHub 克隆

仓库地址：<https://github.com/wenlang-init/languein>。源码、文档、第三方组件与离线模型统一存放在该仓库；大二进制（Whisper 模型 `models/whisper/ggml-small-q5_1.bin`、PP-OCRv6 模型 `models/ppocrv6/ppocrv6_small_rec.onnx`、`third_party/onnxruntime/bin/` 下的 DLL）由 **Git LFS** 管理（见 `.gitattributes`）。克隆前请先安装 Git LFS：

```powershell
git lfs install
git clone https://github.com/wenlang-init/languein.git
cd languein
git lfs pull            # 若克隆时尚未安装 Git LFS，需补拉真实二进制
```

> 如果没有执行 `git lfs pull`，上述大文件位置只是几行 LFS 指针文本，程序会因缺少模型/运行时而无法启动。克隆后的构建产物不会随仓库分发（`.gitignore` 忽略 `build/` 与可执行文件），请按下方步骤用 UCRT64 工具链自行构建；仓库根 `LICENSE` 为 MIT。

环境：`C:\msys64\ucrt64`，本机验证使用 GCC 16.2.0、CMake 4.4.5、Ninja 1.13.2。项目脚本会显式使用该目录下的 `gcc.exe`/`cmake.exe`/`ninja.exe`/`ctest.exe`，不依赖系统 PATH 中已有的编译器。

```powershell
# 在项目根目录 D:\work\DSH\software\input\pinying 下
.\scripts\build_ucrt64.ps1 -RunTests

# 虚拟软键盘窗口（九宫格 / 26 键 / 手写 / 语音 + 朗读文本）
.\build\ucrt64\softkbd.exe

# 单次查询
.\build\ucrt64\pinyin9_cli.exe --query 9466 --limit 8
.\build\ucrt64\pinyin9_cli.exe --query 64427 --limit 5

# 交互模式（输入数字查询，#1 上屏，直接回车看预测，r 重置上下文，c 清空学习，q 退出）
.\build\ucrt64\pinyin9_cli.exe

# 一键脚本化演示
.\build\ucrt64\pinyin9_cli.exe --demo

# 图形界面演示（输入框 + 九键键盘 + 候选列表）
.\build\ucrt64\pinyin9_gui.exe

# 公开 API 的最小完整示例（查询 → 上屏 → 上下文排序）
.\build\ucrt64\pinyin9_quickstart.exe
```

也可以直接使用 CMake（需先把 UCRT64 的 `bin` 放到 PATH 前面）：

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build\ucrt64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe
cmake --build build\ucrt64 --parallel
ctest --test-dir build\ucrt64 --output-on-failure
```

### 最小 C 示例

```c
#include "pinyin9.h"
#include <stdio.h>

int main(void) {
    pinyin9_t *engine = pinyin9_create();
    pinyin9_candidates_t out = {0};
    if (engine == NULL) return 1;

    if (pinyin9_query(engine, "9466", NULL, &out) == PY9_OK) {
        for (size_t i = 0; i < out.count; ++i) {
            printf("%s [%s] %s\n", out.items[i].text, out.items[i].digits,
                   pinyin9_candidate_kind_name(out.items[i].kind));
        }
        if (out.count > 0) pinyin9_commit(engine, out.items[0].text); /* 上屏“中” */
        pinyin9_candidates_free(&out);
    }

    /* 上屏后立即预测下一词；同时也可以用 pinyin9_query(engine, "", NULL, &out)。 */
    if (pinyin9_predict(engine, &out) == PY9_OK) {
        if (out.count > 0) printf("next: %s\n", out.items[0].text);
        pinyin9_candidates_free(&out);
    }
    pinyin9_destroy(engine);
    return 0;
}
```

静态库链接：MSVC 用 `pinyin9.lib`；UCRT64 GCC 用 `build\ucrt64\libpinyin9.a`。完整函数说明见 [接口文档](docs/API.md)。

## 图形界面演示程序

![pinyin9 九宫格 UI 演示](docs/images/ui-demo.png)

`build\ucrt64\pinyin9_gui.exe` 是一个仅依赖 Windows 系统库（User32/GDI32/ComCtl32/Shell32）的原生 Win32 程序，直接链接 `pinyin9` 静态库，适合产品演示和手工测试：

- **输入框**：原生单行滚动 EDIT，可直接键入任意文字；候选上屏会插入当前光标位置。
- **九键输入**：右侧 1–9 数字键（2–9 带字母分组）与底行 `退格`、`0 分隔`、`上屏` 组成 3×4 键盘；1/0 作为分段分隔符，引擎忽略分隔符；2–9 进入九宫格查询。
- **候选区**：显示前 8 个候选，每行包含中文、拼音、完整数字串以及 `精确` / `智能补齐` / `纠错` / `下一词预测` 彩色标签；右侧同时显示候选总数与本次查询耗时。
- **上屏与学习**：点击候选或按“上屏”提交第 1 个候选；上屏后自动清空编码并刷新下一词推荐。顶部 `重置上下文` 保留用户词频，`清空学习` 恢复冷启动。
- **快捷操作**：编码非空时 `退格` 删末位；编码为空时 `退格` 删除输入框最后一个字符；`清空文本` / `清空编码` 分别清理；输入框内按 `Enter` 提交首选、按 `Esc` 清空编码；主窗口获得焦点时也可用键盘数字键、退格、Enter、Esc 操作。
- **自适应 DPI**：界面在 1080×760 逻辑画布上绘制并按 DPI 整体缩放，原生 EDIT 与自绘区域保持对齐。

演示路径：启动后点击 `6 4 4 2 6` → 候选首项“你好” → 点击候选上屏 → 顶部出现“吗 / 世界 / 朋友”等预测；继续点击 `9 4 6 6` 即可看到“中 / 中国 / 种 / 重要…”的智能补齐。

```powershell
# 交互运行
.\build\ucrt64\pinyin9_gui.exe

# 无窗口自动交互回归（CTest 中已包含 gui_selftest）
.\build\ucrt64\pinyin9_gui.exe --self-test build\ucrt64\gui_selftest.log

# 离屏生成文档预览 BMP（不截取桌面，只渲染本程序自己的画布）
.\build\ucrt64\pinyin9_gui.exe --screenshot docs\images\ui-demo.bmp
```

UI 自测通过 `WM_LBUTTONDOWN` / `WM_LBUTTONUP` 对真实命中测试发送点击，覆盖 27 项检查：九键输入、候选上屏、上下文预测、补齐标签、退格/分隔、清空编码、重置上下文、清空学习和输入框直接文本。截图由程序离屏渲染（`--screenshot`），不是系统桌面截图。

## T26 全键盘引擎（26 键 QWERTY）

![t26 全键盘界面演示](docs/images/t26-ui.png)

`t26` 是独立的 C11 静态库（`libt26.a` / `t26::t26`），与九宫格引擎共用 `data/lexicon.tsv` 词库但不共享状态或 API。它面向电脑/实体键盘与手机 26 键全键盘场景：每个音节可以输入完整拼音，也可以只输入首字母，二者还能混用。

| 输入 | 形态 | 结果 |
|---|---|---|
| `zhongguo` | 全拼 | 中国（精确，首选） |
| `zg` | 纯简拼 | 中国 / 这个 / 最高 … |
| `zhongg` | 混拼（zhong + g） | 中国（精确） |
| `zguo` | 混拼（z + guo） | 中国（精确） |
| `zhonggu` | 前缀补齐 | 中国（补齐键 `zhongguo`） |
| `xi'an` | 音节边界 | 西安（只按 xi + an 解析，不出现“先”） |
| `zhonhguo` | 纠错（编辑距离 1） | 中国（更正键 `zhongguo`） |
| 上屏“你好”后 `ma` | 上下文加分 | 吗 排到首位 |

```powershell
# 命令行
.\build\ucrt64\t26_cli.exe --query zhongguo --limit 8
.\build\ucrt64\t26_cli.exe --query zg --limit 6
.\build\ucrt64\t26_cli.exe --query zhongg --limit 6
.\build\ucrt64\t26_cli.exe --query zhonggu --limit 6
.\build\ucrt64\t26_cli.exe --query "xi'an" --limit 6
.\build\ucrt64\t26_cli.exe --query zhonhguo --limit 6
.\build\ucrt64\t26_cli.exe --demo
.\build\ucrt64\t26_cli.exe                      # 交互 REPL：#N 上屏，r/c 重置，q 退出

# 原生 26 键图形界面（输入框 + QWERTY 键盘 + 候选列表 + 上屏按钮）
.\build\ucrt64\t26_gui.exe
.\build\ucrt64\t26_gui.exe --self-test build\ucrt64\t26_gui_selftest.log

# 公开 API 最小示例与基准
.\build\ucrt64\t26_quickstart.exe
.\build\ucrt64\t26_bench.exe
```

T26 特性：

- **形态索引**：为每个词条生成全部“每音节取全拼或首字母”的形态（单字母音节去重），本词库 21,669 词条 → 133,446 形态；统一挂到 26 叉 Trie，`exact` 与 `subtree` 索引结构与 T9 相同。
- **简拼/混拼罚分**：使用简拼的形态在 `exact_score` 上扣 2.6 分，使 `wan` 等全拼完整词优先于同键简拼解释；`abbreviated` 字段标记候选是否含简拼音节。
- **音节补齐罚分**：尾部补齐按“缺字母数 + 缺完整音节数”罚分，避免长专名补齐压过完整短词。
- **音节边界**：输入中的空格或 `'` 记录为边界位；形态必须在该位置开始新音节，因此 `xi'an` 只得到 xi+an 的“西安”，不会得到单音节 `xian` 的“先”。边界只限制音节切分，不改变字母串。
- **纠错**：精确/补齐无法解释且结果很弱时，对输入做一次增/删/改，只接受完整全拼（不走简拼），例如 `zhonhguo → 中国`、`nihap → 你好`、`zhonggup → 中国`；`T26_QUERY_FORCE_FUZZY` 可强制开启。
- **预测与学习**：与 T9 相同的用户一元/二元模型；上屏“你好”后 `ma` 与空输入预测的首位均为“吗”。
- **界面**：`t26_gui.exe` 采用 QWERTY 三行字母键 + `'` 分隔 / 退格键、`上屏首选` 按钮、原生 EDIT 输入框与候选列表；自测 31 项通过，预览由离屏渲染生成。

T26 文档：[设计文档](docs/t26/DESIGN.md) · [开发文档](docs/t26/DEVELOPMENT.md) · [接口文档](docs/t26/API.md) · [测试报告](docs/t26/TEST_REPORT.md)。

## 手写输入引擎（hwr）

![hwr 手写板界面演示](docs/images/hwr-ui.png)

`hwr` 是独立的 C11 静态库（`libhwr.a` / `hwr::hwr`），不依赖拼音词库。**hwr 2.0 不做自研识别算法**：识别由开源第三方 **PP-OCRv6 small** 文字识别模型（PaddleOCR，Apache-2.0）完成，推理使用 **ONNX Runtime 1.31.1**（MIT，随仓库提供的 `onnxruntime.dll`），全部在本机 CPU 离线运行。引擎自身只负责把笔画轨迹渲染成 48×48 灰度图、调用模型、把输出概率解码为汉字候选，以及手写板/CLI/测试集成。

| 输入/调用 | 说明 |
|---|---|
| 模板笔迹“中 / 国 / 你 / 好 / 我 / 手” | 六个字首选全部正确，置信度显示约 100% |
| “国”的笔画顺序与每笔方向全部反转 | 仍首选“国”，置信度约 100%（图像模型与笔顺无关） |
| 只写“中”的前 2 笔 | 模型按当前笔迹猜测，首选“口”（约 34%）；不保证目标字出现 |
| `--exact-only` / `HWR_QUERY_EXACT_STROKES_ONLY` | 只返回示例模板笔画数等于输入笔画数的候选（仅模板库 3,500 字） |
| `--template 中` | 输出“中”的示例模板（每笔 16 个点，坐标 0..1，已转为 x 向右、y 向下的图像坐标） |
| 缺少 `onnxruntime.dll` / 缺少模型或字典 | `hwr_create_ex` 分别返回 `HWR_ERR_BACKEND (-9)` / `HWR_ERR_MODEL (-10)`，CLI 给出明确错误文本 |

```powershell
# 直接运行（CMake 已把 onnxruntime.dll 与 models\ppocrv6\ 复制到 build\ucrt64\）
# 一键演示：模板识别、抖动仿射、边写边识别与 exact-only
.\build\ucrt64\hwr_cli.exe --demo

# 查看示例模板 / 用示例文件查询 / 内联笔迹查询（x 向右、y 向下；笔画用 ; 或换行分隔）
.\build\ucrt64\hwr_cli.exe --template 中
.\build\ucrt64\hwr_cli.exe --file examples\hwr_sample.txt   # 4 笔“中”模板，首选“中”
.\build\ucrt64\hwr_cli.exe --query "100,40 300,50 600,48 900,60; 500,20 505,300 500,700; ..."

# 原生 Win32 手写板（左侧画布，右侧 8 行候选，下方已上屏文本）
.\build\ucrt64\hwr_gui.exe
.\build\ucrt64\hwr_gui.exe --self-test build\ucrt64\hwr_gui_selftest.log
.\build\ucrt64\hwr_gui.exe --screenshot docs\images\hwr-ui.bmp   # 离屏渲染预览

# 公开 API 最小示例与基准
.\build\ucrt64\hwr_quickstart.exe
.\build\ucrt64\hwr_bench.exe
```

HWR 2.0 特性：

- **开源识别核心**：PP-OCRv6 small（PaddleOCR，Apache-2.0）配合 18,708 条字典；输出类别 18,710（blank + 字典 + unknown），只保留 CJK 汉字作为候选。模型与字典原样放在 `models/ppocrv6/`，附模型卡、校验和与来源说明。
- **开源推理运行时**：ONNX Runtime 1.31.1（MIT）的 `onnxruntime.dll` 与 C API 头文件原样放在 `third_party/onnxruntime/`；库运行时动态加载该 DLL，不联网、不需要安装其他 SDK。
- **笔画渲染**：输入 1..24 笔、每笔 1..512 个点；整体按外接框最大边归一化到 200×200 画布内的 160 px 区域（居中等比，缩放/平移不变），用半径 4 px 的圆头笔画线，再双线性缩小到 48×48 并按 `[-1,1]` 复制 3 通道送入模型。
- **候选与置信度**：取模型在每个汉字类别上各时间步 softmax 的最大值作为 `score`（0..1，非校准概率），按 `score` 降序返回候选（默认 10、上限 32），`distance = 1 - score`；`stroke_count` / `complete` 仅根据 3,500 字示例模板给出提示，不参与排序。
- **不要求标准笔顺**：识别基于渲染后的图像；笔画数不必等于标准笔画数，写了一半也会按当前笔迹给出猜测，写完自动重新识别。
- **原生手写板**：`hwr_gui.exe` 提供手写画布（撤销一笔、清空、重新识别、示例笔迹）、候选列表、已上屏文本与键盘快捷键；自测在隐藏窗口沿模板轨迹发送真实 `WM_LBUTTONDOWN/MOUSEMOVE/LBUTTONUP` 消息，共 22 项检查通过。
- **示例模板 y 轴修正**：`src/hwr_templates.inc` 由 `hanzi-writer-data` 2.0.1（Arphic PL）生成，2.0 将源数据的 y 向上坐标翻转为 y 向下图像坐标；模板仅用于示例、模板查询、测试与笔画数提示，不参与识别模型的推理。
- **运行时文件**：分发时需把 `onnxruntime.dll`、`onnxruntime_providers_shared.dll` 与 `models\ppocrv6\{ppocrv6_small_rec.onnx,dict_v6.txt}` 放在 exe 同目录（或通过 `hwr_config_t` / 环境变量 `HWR_PPOCR_MODEL`、`HWR_PPOCR_DICT`、`HWR_ORT_DLL` 指定）。
- **许可透明**：PP-OCRv6 与字典为 Apache-2.0（`LICENSES/APACHE-2.0.txt`）；ONNX Runtime 为 MIT 及其 `ThirdPartyNotices.txt`；示例模板为 Arphic Public License（`LICENSES/ARPHICPL.TXT`）。见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

HWR 文档：[设计文档](docs/hwr/DESIGN.md) · [开发文档](docs/hwr/DEVELOPMENT.md) · [接口文档](docs/hwr/API.md) · [测试报告](docs/hwr/TEST_REPORT.md)。

## 语音输入引擎（asr）

![asr 语音输入界面演示](docs/images/asr-ui.png)

`asr` 是独立的 C11 静态库（`libasr.a` / `asr::asr`），把 16 kHz 单声道语音转写为 UTF-8 文本。**识别核心是开源第三方库 whisper.cpp v1.9.6（MIT）**，使用其公开 C API 与 **Whisper small q5_1** ggml 模型（OpenAI Whisper，MIT）在本地 CPU 推理，不联网。引擎自身只包含：WAV/PCM 适配（混音、重采样）、`whisper_full` 参数封装、识别结果整理与中文标点规范化、线程安全串行化，以及可选的 WinMM 麦克风录音辅助；**不包含自研语音识别模型**。

| 输入/调用 | 说明 |
|---|---|
| 示例语音 6 段（`audio/`） | 默认配置下 5 段与参考文本逐字一致；“明天上午九点开会。”识别为“明天上午9点开会。”（语义一致、数字写法不同） |
| `--file audio/asr_demo.wav` | 识别“你好，欢迎使用语音输入。”（3.46 s 音频，本机推理约 2.5–3.5 s） |
| `--mic` 或 GUI 麦克风按钮 | 默认输入设备采集 16 kHz / 单声道 / 16-bit PCM，再次点击或按 Enter 停止并识别；最长 60 秒 |
| `--language auto` | 自动检测语言并继续转写（示例语音判定为 zh）；`--language en` 等 ISO 代码可指定其他语言 |
| `--beam 1-8` / `--translate` / `--prompt` | 可选束搜索、翻译为英文、覆盖内置简体中文领域提示词（默认提示词有助于输出简体中文） |
| 近静音或少于 0.1 s 音频 | 静音直接返回空文本（不调用模型，避免幻觉）；过短返回 `ASR_ERR_NO_AUDIO (-2)` |

```powershell
# 命令行：识别 WAV / 运行 4 段内置演示 / 使用麦克风
.\build\ucrt64\asr_cli.exe --file audio\asr_demo.wav
.\build\ucrt64\asr_cli.exe --file audio\meeting.wav
.\build\ucrt64\asr_cli.exe --demo
.\build\ucrt64\asr_cli.exe --mic                       # 说话结束后按 Enter 停止并识别

# 原生 Win32 语音输入界面（麦克风录音 / 示例语音 / 上屏到输入框）
.\build\ucrt64\asr_gui.exe
.\build\ucrt64\asr_gui.exe --self-test build\ucrt64\asr_gui_selftest.log
.\build\ucrt64\asr_gui.exe --screenshot docs\images\asr-ui.bmp   # 离屏渲染预览

# 公开 API 最小示例与基准
.\build\ucrt64\asr_quickstart.exe
.\build\ucrt64\asr_bench.exe
```

ASR 1.0 特性：

- **开源识别核心**：内嵌 whisper.cpp v1.9.6 源码子集（`third_party/whisper.cpp/`，原样未改，仅 CPU 后端，静态编译），使用其公开 C API；`models/whisper/ggml-small-q5_1.bin` 为原样 Whisper small q5_1 量化模型（约 181 MB）。
- **音频输入**：`asr_recognize_pcm` 接受 16 kHz 单声道 float PCM；`asr_wav_load_file/memory` 解码 16-bit PCM WAV（单声道或立体声 ≤ 8 声道、任意常见采样率，混音为单声道后线性重采样到 16 kHz）。
- **文本后处理**：`--language zh` 时清理汉字间的多余空格，将半角 `, ! ? ; :` 规范为全角标点；英文等其他语言只做空白规范化。
- **实时录音**：`include/asr_mic.h` 提供可选的 WinMM `waveIn` 采集辅助（`asr_mic_start/stop/cancel/level/elapsed_ms`）；GUI 以 50 ms 定时器绘制实时电平波形，停止录音后同步识别（识别期间界面显示“正在识别，请稍候…”并短暂阻塞约 2–4 秒）。
- **原生语音输入界面**：`asr_gui.exe` 提供大麦克风按钮、波形、识别结果面板、`上屏到输入框`（追加到可编辑的 EDIT）、`清空文本`、`示例语音`（依次载入 3 段自带 WAV）与 `重新识别`；键盘 `Space` 开始/停止、`Enter` 停止并识别、`Esc` 取消录音/清空已上屏文本。自测在隐藏窗口通过真实按钮/键盘消息与 3 段示例 WAV 走完整识别链路，共 20 项检查通过。
- **线程模型**：同一引擎的 `asr_recognize_pcm` 由内部 SRW 锁串行化（whisper.cpp 上下文不支持同实例并发推理），不同引擎可并行；引擎创建（加载模型）约 0.1–0.3 秒。
- **内置示例语音**：`audio/` 下 6 段 16 kHz WAV 由 Windows SAPI（Microsoft Huihui，zh-CN）合成，用于演示与回归测试；来源与参考文本见 [audio/README.md](audio/README.md)。

ASR 文档：[设计文档](docs/asr/DESIGN.md) · [开发文档](docs/asr/DEVELOPMENT.md) · [接口文档](docs/asr/API.md) · [测试报告](docs/asr/TEST_REPORT.md)。

## 虚拟软键盘与文字朗读（softkbd + tts）

![softkbd 虚拟软键盘（九宫格模式）](docs/images/softkbd-ui.png)

`softkbd.exe` 是一个 1200×880 的原生 Win32 虚拟软键盘窗口：顶部是共享的多行文本输入区与 **朗读文本 / 停止朗读 / 清空文本** 按钮，中间是四个模式标签 `九宫格 T9` / `26 键全键盘` / `手写输入` / `语音输入`，主面板随标签切换；所有输入方式的候选/识别结果都上屏到同一个可编辑文本区。新增的文字转语音输出由独立库 `tts`（`include/tts.h`、`libtts.a`）提供，后端是 Windows 自带的 **SAPI 5** 语音合成引擎（本机选中 `Microsoft Huihui Desktop - Chinese (Simplified)`），离线、无需模型下载。

| 26 键全键盘 | 手写输入 | 语音输入 |
|---|---|---|
| ![softkbd 26 键模式](docs/images/softkbd-t26.png) | ![softkbd 手写模式](docs/images/softkbd-hwr.png) | ![softkbd 语音模式](docs/images/softkbd-asr.png) |

```powershell
# 启动虚拟软键盘窗口
.\build\ucrt64\softkbd.exe

# 自动交互回归：九宫格 / 26 键 / 手写 / 语音 / SAPI 朗读（隐藏窗口；不访问麦克风）
.\build\ucrt64\softkbd.exe --self-test build\ucrt64\softkbd_selftest.log
Get-Content build\ucrt64\softkbd_selftest.log

# 离屏渲染预览（--mode 可选 t9（默认）/ t26 / hwr / asr）
.\build\ucrt64\softkbd.exe --screenshot docs\images\softkbd-ui.bmp --mode t9

# TTS 库单元测试（独立运行；CTest 已包含）
.\build\ucrt64\tts_tests.exe
```

**窗口功能一览**：

- **文本输入区**：顶部原生多行 EDIT（最多 16,384 字符），四种输入方式共用；可直接用键盘编辑。`清空文本` 清空 EDIT（若正在朗读会先停止），保留各输入法的编码/笔画/识别结果。
- **九宫格 T9 模式**：右侧 3×4 数字键区（`1 2 3 / 4 5 6 / 7 8 9 / 退格 0 上屏`），左侧编码面板 + 8 行候选（序号、候选、拼音、`精确/补齐/纠错/预测` 标签），底部 `上屏首选` / `清空编码` / `重置上下文`。示例：`9466 → 中、中国`，`64427 → 你好`（纠错），上屏后自动显示下一词预测。
- **26 键全键盘模式**：QWERTY 字母键 + `'` 分隔键 + `退格` / `上屏首选`；8 行候选与拼音/类型标签。支持全拼、简拼 `zg → 中国`、混拼、`xi'an → 西安`、前缀补齐、纠错与下一词预测。
- **手写输入模式**：左侧 572×448 画布（鼠标/触控笔逐笔书写，十字虚线引导，抬笔自动识别，不要求笔顺）；右侧 8 行手写候选（汉字、置信度、完整/部分/无模板）；按钮 `撤销一笔` / `清空手写` / `重新识别` / `示例笔迹`（中/国/你/好）；点击候选上屏并清空画布。后端为 hwr 2.0（PP-OCRv6 small + ONNX Runtime）。
- **语音输入模式**：麦克风按钮 / `开始录音`（默认设备，16 kHz 单声道，最长 60 秒，实时波形，Enter 停止并识别、Esc 取消）、`示例语音`（依次 asr_demo / weather / offline）、`重新识别`；右侧识别结果面板 + 音频/推理耗时/语言/片段数 + `上屏到输入框`。后端为 asr 1.0（whisper.cpp + Whisper small q5_1），结果面板等待期间同步推理约 2–4 秒。
- **文字朗读（TTS）**：`朗读文本` 读取共享 EDIT 并通过 SAPI 异步朗读（不阻塞界面，标签右侧显示“● 正在朗读…”与语音名，结束后自动回到就绪）；`停止朗读` 清空队列立即停止；空文本不启动并提示。TTS 单元测试验证 `tts_save_wav` 导出 16 kHz/单声道/16-bit PCM WAV（110,606 字节，3.46 s，峰值 28023）。
- **独立 TTS 库 API**：`tts_create_ex`（自动选中文语音或按 `voice_name` 子串选语音、设置 rate -10..10、volume 0..100）、`tts_speak`（同步/异步）、`tts_stop`、`tts_is_speaking`、`tts_set_rate`、`tts_set_volume`、`tts_get_info`、`tts_save_wav`、`tts_destroy`。基于 Windows SAPI 5 COM（`ISpVoice` / `ISpStream`），不是开源跨平台合成库，也不随项目分发语音包。
- **单进程集成**：`softkbd.exe` 同时链接 pinyin9、t26、hwr、asr、tts 与内嵌 whisper.cpp，静态嵌合 C++ 运行时；运行时仍需要 `onnxruntime.dll`、`models/ppocrv6/`、`models/whisper/ggml-small-q5_1.bin` 与 `audio/` 示例 WAV（CMake 已复制到 `build/ucrt64/`）。

**边界**：softkbd 是自带文本输入区的独立窗口，**不是全局键鼠注入/TSF 输入法**，不会向其它前台应用发送按键；TTS 依赖 Windows 已安装的 SAPI 语音（无中文语音时无法保证中文朗读）；GUI 暂未提供语速/音量/语音选择控件与导出按钮（API 已支持）；真实键鼠、真实麦克风录音和扬声器听感未做人工验收。详见 [softkbd 文档](docs/softkbd/README.md) · [TTS 文档](docs/softkbd/TTS.md) · [softkbd/tts 测试报告](docs/softkbd/TEST_REPORT.md)。

## 项目结构

| 路径 | 说明 |
|---|---|
| `include/pinyin9.h` | 唯一公开头文件：类型、错误码、查询选项、全部 C API |
| `src/pinyin9_engine.c` | 检索核心、补齐、纠错、预测、学习、候选去重与排序 |
| `src/pinyin9_lexicon.c` | 内嵌 TSV 解析、数字 Trie 与 exact/subtree 索引构建 |
| `src/pinyin9_utils.c` | 键位映射、拼音转数字、错误与选项辅助 |
| `src/main.c` | CLI：`--query`、交互 REPL、`--demo` |
| `examples/gui_demo.c` | 原生 Win32 图形演示与 GUI 自测：输入框、九键、候选列表 |
| `data/lexicon.tsv` | 生成后的可读词库（`text / pinyin / weight`） |
| `data/curated.tsv` | 人工补充词条（83 条，含常见短句、多音字与 T26 高频词） |
| `include/t26.h` | T26 引擎公开头文件：类型、错误码、查询选项、全部 C API |
| `src/t26_engine.c` / `src/t26_lexicon.c` / `src/t26_utils.c` | T26 核心：全拼/简拼/混拼形态、Trie、DP、补齐、纠错、预测与学习 |
| `src/t26_cli.c` | T26 命令行：单次查询、REPL、`--demo` |
| `examples/t26_gui.c` | T26 原生 Win32 界面演示：26 键 QWERTY 键盘、输入框、候选列表、GUI 自测 |
| `examples/t26_quickstart.c` | T26 公开 API 最小示例 |
| `tests/test_t26.c` / `tests/test_t26_cli.py` / `tests/bench_t26.c` | T26 单元测试、CLI 黑盒测试与基准 |
| `docs/t26/` | T26 设计、开发、接口文档与测试报告 |
| `docs/images/t26-ui.png` | T26 界面演示预览 |
| `include/hwr.h` | 手写引擎公开头文件（2.0.0）：类型、错误码、查询选项、配置与全部 C API |
| `src/hwr_engine.c` / `src/hwr_utils.c` | 引擎生命周期、候选封装与模板笔画信息、辅助函数 |
| `src/hwr_ort.c` / `src/hwr_ort.h` | PP-OCRv6 后端：运行时资产查找与 ONNX Runtime 动态加载、笔画渲染、推理、解码与排序 |
| `src/hwr_templates.inc` | 生成的 3,500 字示例模板（Arphic 数据，已翻转 y 轴；含修改声明） |
| `src/hwr_internal.h` | 手写引擎内部数据结构 |
| `src/hwr_cli.c` | 手写命令行：`--query`、`--template`、`--file`、`--demo` |
| `examples/hwr_gui.c` | 原生 Win32 手写板演示与 GUI 自测 |
| `examples/hwr_quickstart.c` | 手写公开 API 最小示例 |
| `examples/hwr_sample.txt` | 示例笔迹文件：4 笔“中”模板，供 `--file` 演示 |
| `tests/test_hwr.c` / `tests/test_hwr_cli.py` / `tests/bench_hwr.c` | 手写单元测试（5,132 项检查）、CLI 黑盒测试（107 项）与基准 |
| `tools/build_hwr_templates.py` | 示例模板生成/校验脚本（Python 3 标准库，y 轴翻转） |
| `models/ppocrv6/` | 第三方 PP-OCRv6 small 模型、字典、模型卡、`README.md` 与 `SHA256SUMS` |
| `third_party/onnxruntime/` | 第三方 ONNX Runtime 1.31.1 DLL、C API 头文件、`LICENSE`、`ThirdPartyNotices.txt`、`README.md` 与 `VERSION` |
| `docs/hwr/` | 手写设计、开发、接口文档与测试报告 |
| `docs/images/hwr-ui.png` | 手写板界面演示预览（离屏渲染） |
| `LICENSES/ARPHICPL.TXT` | Arphic Public License 全文（示例模板数据许可） |
| `LICENSES/APACHE-2.0.txt` | Apache License 2.0 全文（PP-OCRv6 模型与字典许可） |
| `include/asr.h` / `include/asr_mic.h` | 语音引擎公开头文件（1.0.0）：识别/ WAV / 错误码与可选麦克风采集辅助 |
| `src/asr_engine.c` / `src/asr_utils.c` | 模型查找、whisper.cpp C API 调用、中文文本规范化、版本/默认值/释放辅助 |
| `src/asr_wav.c` / `src/asr_mic.c` | WAV 解码与重采样；WinMM 麦克风录音辅助（非 Windows 为桩） |
| `src/asr_cli.c` | 语音命令行：`--file`、`--demo`、`--mic`、语言/模型/提示词选项 |
| `examples/asr_gui.c` | 原生 Win32 语音输入界面演示与 GUI 自测 |
| `examples/asr_quickstart.c` | 语音公开 API 最小示例 |
| `tests/test_asr.c` / `tests/test_asr_cli.py` / `tests/bench_asr.c` | 语音单元测试（155 项检查）、CLI 黑盒测试（52 项）与基准 |
| `audio/` | 6 段 SAPI 合成示例 WAV 与 `README.md`（参考文本、来源、时长） |
| `models/whisper/` | 第三方 Whisper small q5_1 ggml 模型、`README.md`、`SHA256SUMS` 与 OpenAI Whisper MIT 许可证 |
| `third_party/whisper.cpp/` | 内嵌的 whisper.cpp v1.9.6 源码子集、`LICENSE`、`PROVENANCE.md` 与 OpenAI Whisper 许可证 |
| `docs/asr/` | 语音设计、开发、接口文档与测试报告 |
| `docs/images/asr-ui.png` | 语音输入界面演示预览（离屏渲染） |
| `include/tts.h` | 文字转语音公开头文件（1.0.0）：配置/信息/错误码/朗读/停止/WAV 导出 C API |
| `src/tts.c` / `src/tts_utils.c` | Windows SAPI 5 COM 封装（自动选中文语音、ISpVoice 朗读、ISpStream 导出 WAV）与辅助函数 |
| `examples/softkbd.c` | 统一虚拟软键盘窗口（T9/26 键/手写/语音 + 朗读控件）、GUI 自测与离屏预览 |
| `tests/test_tts.c` | TTS 单元测试（92 项检查；CTest `tts_unit`） |
| `docs/softkbd/` | 虚拟软键盘使用/设计说明、TTS API 文档与测试报告 |
| `docs/images/softkbd-ui.png` 等 | 虚拟软键盘四模式预览：`softkbd-ui.png`（九宫格）、`softkbd-t26.png`、`softkbd-hwr.png`、`softkbd-asr.png` |
| `data/SOURCES.md` | 数据来源、清洗规则、哈希与重新生成方法 |
| `tools/build_lexicon.py` | 词库生成/校验脚本（Python 3 标准库） |
| `tests/test_pinyin9.c` | C 单元/行为测试（878 项断言） |
| `tests/test_cli.py` | CLI 黑盒集成测试（34 项断言） |
| `tests/run_gui_selftest.cmake` | CTest 包装器：运行 GUI 自测并输出日志 |
| `examples/quickstart.c` | 公开 API 的最小完整示例（CMake 目标 `pinyin9_quickstart`） |
| `tests/bench_pinyin9.c` | 查询延迟与冷启动基准 |
| `docs/DESIGN.md` | 设计文档：架构、数据结构、算法、排序与取舍 |
| `docs/DEVELOPMENT.md` | 开发文档：环境、构建、测试、改词库、扩展与发布检查 |
| `docs/API.md` | 接口文档：逐函数说明、所有权、线程模型、示例 |
| `docs/TEST_REPORT.md` | 测试验证报告：环境、命令、结果、基准与限制 |
| `docs/images/ui-demo.png` | GUI 演示截图（由 `--screenshot` 离屏渲染生成） |

## 验证概要

本机以 UCRT64 Release 构建执行（完整记录见 [根测试报告](docs/TEST_REPORT.md)；各引擎专项见 [hwr](docs/hwr/TEST_REPORT.md)、[asr](docs/asr/TEST_REPORT.md)、[softkbd/tts](docs/softkbd/TEST_REPORT.md)）：

- 干净构建（pinyin9、t26、hwr、asr、tts、softkbd 与内嵌 whisper.cpp）：**97 个 Ninja 构建步骤，GCC 编译告警 0**（配置阶段有 2 条第三方 whisper.cpp 的 CMake 提示）。
- `ctest`：**14/14 通过**（最终干净构建总耗时 152.47 s，随机器负载波动）。pinyin9：C 单元测试 878 项断言、CLI 集成测试 34 项断言、GUI 自测 27 项检查全部通过；T26：C 单元测试 849 项断言、CLI 集成测试 37 项断言、GUI 自测 31 项检查全部通过；hwr：C 单元测试 **5,132 项检查**、CLI 集成测试 **107 项检查**、GUI 自测 **22 项检查**全部通过；asr：C 单元测试 **155 项检查**、CLI 集成测试 **52 项检查**、GUI 自测 **20 项检查**全部通过；tts：C 单元测试 **92 项检查**（3.23 s）全部通过；softkbd：GUI 交互自测 **47 项检查**（7.32 s）全部通过。
- 手写专项（PP-OCRv6 small + ONNX Runtime）：3,500 个示例模板逐一识别 top1 **3,448/3,500（98.5%）**、top5 **3,497/3,500（99.9%）**；48 个常用字精确 top1 46/48、抖动+仿射 47/48、纯仿射 46/48、稀疏 4 点加噪 top5 48/48。另用同一模型对 31 张公开 CASIA-HWDB 真实手写测试图片做 Python 探针，top1 30/31；该探针是图片直接输入模型，不等同于本引擎的笔画渲染管线，也不代表真实鼠标手写验收。
- 语音专项（whisper.cpp v1.9.6 + Whisper small q5_1）：6 段 SAPI 合成朗读语音中 5 段与参考文本逐字一致，`meeting.wav` 输出“明天上午9点开会。”（参考“九点”）；4 段 `--demo` 4/4 逐字一致；`--language auto` 对 weather.wav 判定 zh 并正确转写；模型加载平均 111.13 ms，3 段 2.4–4.0 s 语音整段推理 2.59–2.92 s（约 0.92–1.42× 实时）。以上为合成语音结果；**真实麦克风录音、噪声/口音准确率未验证**，仅探测了默认录音设备打开后立即停止的错误路径。
- 虚拟软键盘与 TTS：`softkbd_gui_selftest` 47 项通过——T9 `9466→中/中国`、`64427→你好`，T26 `zg→中国`、`xi'an→西安`，鼠标轨迹手写“中”/示例“国”/撤销/清空，语音示例 asr_demo.wav 识别并上屏/重新识别，SAPI 选中中文语音、导出 110,606 字节 3.46 s WAV、静音下异步朗读进入 speaking=1 并可停止、空文本不朗读；四个模式预览图已目视检查。**真实键鼠/麦克风/扬声器听感未做人工验收**。
- 覆盖：键位/拼音映射、输入校验、精确词条、同音与切分、补齐、纠错增删改、查询选项/上限、预测、上下文切换、用户学习、重置/清空、提交校验、64 位上限与分隔符；手写部分覆盖版本/配置/错误码、输入校验、全部模板识别、合成扰动不变性、笔画顺序反转、缩放平移不变性、部分笔画候选与排序契约、exact-only 过滤、模板查询、运行时/模型缺失诊断与 GUI 交互自测；语音部分覆盖版本/配置/错误码、WAV 解码与重采样、6 段资产、3 段实际识别、静音/NaN/长度/格式/模型缺失错误、beam=2、自动语言检测、同引擎并发串行化、CLI 与 GUI 交互自测；softkbd/tts 覆盖统一窗口四模式交互、共享 EDIT、SAPI 语音选择/语速/音量/异步朗读/停止/静音与参数错误、WAV 导出完整性与四模式离屏预览。

## 智能补齐的工作方式（一图看懂）

```text
用户输入 9466
             │
             ▼
      数字 Trie 精确匹配 ── 完整切分（如“一末”）
             │
             ├── 沿尾部路径走到节点 "9466"，取其子树 top 候选
             │     “中”  ← 94664  （缺 1 位，补齐罚分）
             │     “中国”← 94664486（缺 4 位）
             │     “重要”← 94664926 …
             ▼
      统一得分排序后返回：中、中国、种、重、众、重要、中心、重大 …
```

补齐只发生在**当前输入的最后一段**：引擎不会在用户尚未输入的中间位置凭空扩展。每个补齐候选都带有完整的 `digits` 与 `pinyin`，并标记 `PY9_CAND_COMPLETION`。下一词预测则是另一条独立路径：空输入时返回 `PY9_CAND_PREDICTION`，不消耗用户数字输入。

## 已知边界与取舍

- 这是**数字九宫格**输入，不是全拼字母键盘：用户不指定字母，因此同音字、同数字切分天然多候选；引擎用词频先验、补全罚分与上下文尽量把最可能的放前面。
- 输出是简体中文；词库只含《通用规范汉字表》一级字表内的汉字（3,500 字），生僻字、繁体、人名地名专用字与纯英文词不在默认词库内。
- 多音字通过“短语整词读音 + 有限单字次读音”解决，未实现完整分词 POS/形态消歧；罕见搭配的整句首选可能不是自然语言最优。
- 纠错只做编辑距离 1，并且是**回退**：存在高置信精确结果时默认不搜；`PY9_QUERY_FORCE_FUZZY` 可强制打开。
- 默认候选上限 20、最大 64；输入最多 64 个数字；候选文本缓冲上限 256 字节（约 85 汉字），足够单次输入的最长组句。
- 性能与候选排序为单线程桌面/嵌入式场景设计；未对同实例写操作做内部加锁。超长错误输入触发最坏情况纠错时延会明显上升，详见测试报告。
- 内置下一词表是小型规则表（用于演示上下文能力），不是大规模统计语言模型；用户二元学习表最多 256 条、词频表最多 256 条，满时按规则淘汰/降级。
- 图形界面为原生 Win32 演示程序，不是跨平台 Qt/Web 前端；自绘区域在非 100% DPI 下采用逻辑画布整体缩放（原生 EDIT 保持 DPI 缩放），界面文本使用 Windows 自带的 Microsoft YaHei UI / Segoe UI / Consolas 字体。
- **手写（hwr 2.0）**：仅识别**单个 CJK 汉字**，不做整词/整句连写；识别效果取决于开源 PP-OCRv6 模型，形近字（如 日/曰、今/以）和潦草书写仍可能误判，`score` 未经校准；写了一半会按当前笔画猜测，不保证目标字出现。需随程序分发约 40 MB 的运行时资产（`onnxruntime.dll` + 模型 + 字典），当前运行时加载只实现 Windows x64。本次完成了模板/合成扰动测试、GUI 窗口消息自测与真实 HWDB 图片的模型探针，但**未完成真实用户鼠标/触控笔手写的系统级手工验收与准确率统计**。PP-OCRv6（Apache-2.0）、ONNX Runtime（MIT）与示例模板（Arphic PL）的许可义务见第三方声明。
- **语音（asr 1.0）**：模型是通用 Whisper small（q5_1 量化），对清晰朗读的中文效果较好，但对嘈杂环境、口音、即兴口语、专有名词/生僻词可能出错；示例语音为 SAPI 合成朗读，不是真实麦克风人群测试。关闭内置提示词（`initial_prompt=""`）时模型可能输出繁体（如“天氣”）；`score`/置信度不在本 API 中提供。识别为离线批处理式：录音结束后整段推理（本机约 2–4 秒），不支持边说边出的流式字幕；单段录音上限 60 秒，内存至少需要数百 MB。需要分发约 181 MB 的模型文件 `models/whisper/ggml-small-q5_1.bin`；`--mic`/GUI 实时录音依赖 Windows 音频输入设备与 WinMM。真实麦克风语音的准确率、延迟和无权限/无设备场景仍需在目标机器上实测（本机只验证了设备打开后立即停止的错误路径，未进行真人长时间录音测试）。
- **虚拟软键盘 / 朗读（softkbd + tts）**：窗口写入自带的共享 EDIT，不是向其它应用注入按键的全局软键盘/TSF 输入法；TTS 使用 Windows 系统 SAPI 5 语音（非开源跨平台库），可用性与朗读效果取决于系统安装的中文语音，本机为 Microsoft Huihui Desktop；多音字、数字、英文缩写读音未调优，GUI 无语音/语速/音量选择或导出按钮，无暂停/续读/SSML；语音页识别在主线程同步等待 2–4 秒；自测在静音音量下验证 SAPI 状态并用 WAV 导出校验内容，未做真人听感、真实鼠标键盘或真实麦克风录音验收。

## 数据与许可

- 本项目原创代码、脚本、文档与 `data/curated.tsv`：MIT，见 [LICENSE](LICENSE)。
- 词库来自 `@pinyin-pro/data` 1.3.1（MIT），清洗后嵌入；声明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 与 [data/SOURCES.md](data/SOURCES.md)。
- 汉字白名单来自《通用规范汉字表》一级字表（3,500 字），来源与说明见 [data/SOURCES.md](data/SOURCES.md)。
- 手写识别模型与字典来自 PaddleOCR 的 PP-OCRv6 small（Apache License 2.0，原样存放于 `models/ppocrv6/`）；许可证全文见 [LICENSES/APACHE-2.0.txt](LICENSES/APACHE-2.0.txt)，来源与哈希见 [models/ppocrv6/README.md](models/ppocrv6/README.md)。
- 手写推理运行时为 ONNX Runtime 1.31.1（MIT License，Copyright (c) Microsoft Corporation），原样存放于 `third_party/onnxruntime/`，附 `LICENSE` 与 `ThirdPartyNotices.txt`；说明见 [third_party/onnxruntime/README.md](third_party/onnxruntime/README.md)。
- 手写示例模板来自 `hanzi-writer-data` 2.0.1（Arphic Public License，非 MIT），生成并内嵌于 `src/hwr_templates.inc`，仅用于示例/模板查询/笔画数提示；修改声明（含 y 轴翻转）与无担保说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)，许可证全文见 [LICENSES/ARPHICPL.TXT](LICENSES/ARPHICPL.TXT)。
- 语音识别库为 whisper.cpp v1.9.6（MIT License，Copyright (c) 2023-2026 The ggml authors），内嵌源码子集位于 `third_party/whisper.cpp/`，许可证与来源见其中的 `LICENSE` 与 `PROVENANCE.md`。
- 语音模型为 OpenAI Whisper small 的 ggml q5_1 量化版本（MIT License，Copyright (c) 2022 OpenAI），原样存放于 `models/whisper/`；来源、哈希与许可见 [models/whisper/README.md](models/whisper/README.md)，许可证全文见 [models/whisper/LICENSE-openai-whisper.txt](models/whisper/LICENSE-openai-whisper.txt)。
- `audio/` 下的示例 WAV 由本项目使用 Windows SAPI 合成，随项目按 MIT 发布；来源见 [audio/README.md](audio/README.md)。
- `softkbd` 虚拟软键盘与 `tts` 文字转语音封装为本项目原创代码（MIT，见 [LICENSE](LICENSE)）。
- 朗读输出使用 Windows 自带的 SAPI 5 语音合成组件（系统组件，不随仓库分发代码、DLL 或语音包，其使用受 Windows 许可约束）；本机语音为 Microsoft Huihui Desktop（zh-CN）。
