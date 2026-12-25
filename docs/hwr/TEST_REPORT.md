# hwr 测试报告 — 2.0.0（PP-OCRv6 + ONNX Runtime）

- 日期：2026-12-25（Asia/Shanghai）
- 版本：hwr 2.0.0（hwr 1.0 的模板匹配识别器已被替换）
- 平台：Windows x64，PowerShell 7.7.1
- 编译器：`C:\msys64\ucrt64\bin\gcc.exe`（GCC 16.2.0，Rev6，MSYS2 UCRT64）
- 构建工具：UCRT64 CMake 4.4.5、Ninja 1.13.2、CTest 4.4.5
- Python：3.14.0（CLI 黑盒测试与模型探针；探针使用 onnxruntime 1.31.1 + Pillow + numpy）
- 识别模型：PP-OCRv6 small（PaddleOCR，Apache-2.0），SHA-256 `5435fd747c9e0efe15a96d0b378d5bd157e9492ed8fd80edf08f30d02fa24634`
- 推理运行时：ONNX Runtime 1.31.1（MIT），`onnxruntime.dll` SHA-256 `4954a566ecba81adf98668413102bf5ee9fe9f61b098f2412a90b407d1ba53e2`

本报告中所有数字均来自本机实际执行；基准是墙钟时间，会随机器和负载波动。手写准确率部分严格区分“模板/合成扰动测试”“真实图片模型探针”和“未做的物理手写验收”。

## 1. 结论摘要

| 验证项 | 结果 |
|---|---|
| 干净目录 UCRT64 Release 配置并构建 | 成功，**42 个构建步骤**，零编译器告警 |
| CTest（9 个测试） | **9/9 通过**，最终干净构建总耗时 52.60 s（前一次同逻辑构建 45.46 s） |
| hwr C 单元测试 | **5,132 项检查，0 失败**（约 25 s） |
| hwr CLI 黑盒测试 | **107 项检查，0 失败**（约 13 s） |
| hwr GUI 自测 | **22 项检查，0 失败**（隐藏窗口 + 窗口消息） |
| 3,500 个示例模板逐一识别 | top1 **3,448/3,500（98.5%）**；top5 **3,497/3,500（99.9%）** |
| 48 个常用字模板 | 精确 top1 **46/48**；抖动+仿射 top1 **47/48**；纯仿射 top1 **46/48**；稀疏 4 点+噪声 top5 **48/48** |
| 演示（中/国/你/好/我/手） | 6/6 首选正确、置信度显示约 100% |
| CLI `--demo` 抖动仿射“你” | 首选“你”，置信度 100.0% |
| 候选一致性/排序契约 | 全部通过（见第 3 节） |
| 模板生成器 `--check` | 输出 `generated files are up to date` |
| 引擎创建（含 ORT 会话+模型加载） | 两次干净构建运行平均 **204.797 ms** / **247.566 ms**（各 5 次，随负载波动） |
| 单次识别延迟 | 约 **5–14 ms**（基准两次运行 5.4–9.4 ms 与 6.6–13.4 ms；最终 demo 单次 7.6–13.7 ms；7 个模板，1 至 24 笔） |
| 真实 HWDB 手写图片模型探针（非本引擎笔画管线） | top1 **30/31（96.8%）**，见第 6 节 |
| GUI 预览 | `docs/images/hwr-ui.png`（1160×780，由 `--screenshot` 离屏渲染的 BMP 转 PNG） |

## 2. 复现命令

```powershell
cd D:\work\DSH\software\input\pinying
.\scripts\build_ucrt64.ps1 -Clean -RunTests          # 干净构建 + 全部 CTest
ctest --test-dir build\ucrt64 --output-on-failure
.\build\ucrt64\hwr_tests.exe
python tests\test_hwr_cli.py build\ucrt64\hwr_cli.exe
.\build\ucrt64\hwr_gui.exe --self-test build\ucrt64\hwr_gui_selftest.log
Get-Content build\ucrt64\hwr_gui_selftest.log
.\build\ucrt64\hwr_bench.exe
.\build\ucrt64\hwr_cli.exe --demo
.\build\ucrt64\hwr_quickstart.exe
# 模板生成器校验（需要 hanzi-writer-data 2.0.1 解压目录）
python tools\build_hwr_templates.py --data <data-dir> --check
```

干净构建使用 `C:/msys64/ucrt64/bin/gcc.exe`，配置阶段将 `onnxruntime.dll`、`onnxruntime_providers_shared.dll` 与 `models/ppocrv6/{ppocrv6_small_rec.onnx,dict_v6.txt}` 复制到 `build/ucrt64\` 下。

## 3. CTest 与单元测试

`ctest --test-dir build\ucrt64 --output-on-failure` 输出：

```text
Test project D:/work/DSH/software/input/pinying/build/ucrt64
    Start 1: unit
1/9 Test #1: unit .............................   Passed    0.60 sec
    Start 2: cli_integration
2/9 Test #2: cli_integration ..................   Passed    1.09 sec
    Start 3: gui_selftest
3/9 Test #3: gui_selftest .....................   Passed    0.30 sec
    Start 4: t26_unit
4/9 Test #4: t26_unit .........................   Passed    1.98 sec
    Start 5: t26_cli_integration
5/9 Test #5: t26_cli_integration ..............   Passed    3.99 sec
    Start 6: t26_gui_selftest
6/9 Test #6: t26_gui_selftest .................   Passed    0.54 sec
    Start 7: hwr_unit
7/9 Test #7: hwr_unit .........................   Passed   28.11 sec
    Start 8: hwr_cli_integration
8/9 Test #8: hwr_cli_integration ..............   Passed   15.31 sec
    Start 9: hwr_gui_selftest
9/9 Test #9: hwr_gui_selftest .................   Passed    0.67 sec

100% tests passed out of 9

Total Test time (real) =  52.60 sec
```

`build\ucrt64\hwr_tests.exe`（直接运行，约 25 秒）：

| 测试组 | 结果 | 检查数 | 说明 |
|---|---|---:|---|
| `version_and_options` | PASS | 27 | 版本 2.0.0、错误文本、config/options 默认值、`hwr_create_ex` 参数/缺模型错误码 |
| `stats_and_templates` | PASS | 158 | 模板统计、`三`/`人` 方向回归、模板查询边界 |
| `input_validation` | PASS | 27 | 空指针、0/超限笔画、非法笔画、NaN/Inf、非法选项、候选上限截断、单点/24 点退化输入、释放语义 |
| `exact_recognition_all_templates` | PASS | 5 | 全部 3,500 模板 top1/top5、候选契约；top1 **3448**、top5 **3497** |
| `jitter_invariance` | PASS | 4,516 | 48 个常用字：精确 top1 46、抖动+仿射 top1 47、纯仿射 top1 46、稀疏+噪声 top5 48 |
| `partial_and_ordering` | PASS | 390 | 前 2 笔首选“口”；候选不变量；exact-only（2 笔 19 字、4 笔中）；笔画顺序反转“国”仍首选；单点输入 |
| `max_strokes_template` | PASS | 9 | 24 笔模板首选正确、`complete=1`、`stroke_count=24`；24 个单点笔画不崩溃 |
| **合计** | **全部 PASS** | **5,132** | 0 失败 |

单元测试标准输出节选：

```text
hwr 2.0.0 — UCRT64 C11 unit tests (PP-OCRv6 + ONNX Runtime backend)
version_and_options                        PASS (27 checks)
stats_and_templates                        PASS (158 checks)
input_validation                           PASS (27 checks)
  exact-template top1=3448/3500, top5=3497/3500, max distance(of top1)=0.9955
exact_recognition_all_templates            PASS (5 checks)
  common[48]: exact top1=46, jitter+affine top1=47, pure affine top1=46, sparse(4pts)+noise top5=48
    exact misses : 今>以 日>曰
    jitter misses: 今>以
    affine misses: 今>以 日>曰
jitter_invariance                          PASS (4516 checks)
partial_and_ordering                       PASS (390 checks)
max_strokes_template                       PASS (9 checks)

5132 checks, 0 failure(s)
```

解读：

- 3,500 个模板逐一识别 top1 98.5%、top5 99.9%；52 个 top1 误判主要是形近字/简单字，例如“匕→七”“卜→上”。这证明模型与笔画渲染管线在**干净标准字形**上可用，但绝不等于真实手写准确率。
- 48 个常用字精确识别 46/48，误判为“今→以”“日→曰”；加入随机点位抖动、旋转、缩放、平移后 47/48；纯缩放平移 46/48；每笔只取 4 个稀疏点并加噪声时 top5 仍 48/48（top1 46/48，稀疏 top1 未达标的为“习→才”“朋→月”）。
- 测试中的“抖动/仿射/稀疏”是模板轨迹的合成扰动，不是采集自真人手写。

## 4. CLI 黑盒测试

`python tests\test_hwr_cli.py build\ucrt64\hwr_cli.exe`：**107 项检查，0 失败**（8 组全部 PASS）。

| 组 | 覆盖内容 |
|---|---|
| `test_version_and_help` | 版本 `hwr 2.0.0`；帮助含 PP-OCRv6、ONNX Runtime、Apache-2.0、MIT、Arphic、ARPHICPL.TXT；无参数打印用法 |
| `test_template_query_and_file` | `--template 中` 4 笔×16 点；`三` 三笔平均 y 从上到下递增（方向回归）；内联查询首选“中”置信度≥99%、第二“申”；候选格式解析、`distance=1-confidence`、默认 10 个、`--limit 3/32`；临时文件 `--file` |
| `test_exact_only_and_partial` | 前 2 笔首选“口”约 34%、笔画 2/3、`stroke count differs`；候选含 `no template`；`--exact-only` 只出 19 个 2/2 `complete`；完整“中” exact-only 只出 4/4 且首选“中” |
| `test_other_characters` | 国(8)、你(7)、好(6)、手(4)、我(7)、道(12)、警(19)：模板笔画数正确、查询首选自身且置信度≥90%、`complete` 字段一致 |
| `test_invariance` | 将“国”每笔点序与笔序反转仍首选“国”；坐标×432 再平移(-120,+77) 仍首选“国”；“中”逐点抖动仍首选“中” |
| `test_invalid_inputs` | 非数字、单笔两点、单点、空查询、畸形点、NaN、未知模板字、limit 0、未知选项、缺文件、>24 笔 |
| `test_backend_failure_diagnostics` | `HWR_ORT_DLL` 指向缺失 DLL → 退出码 2 且提示 onnxruntime；`HWR_PPOCR_MODEL` 指向缺失文件 → 退出码 2 且提示 PP-OCRv6；`--demo` 同样干净失败 |
| `test_demo` | 演示文本含后端说明、六个常用字首选全部正确、抖动“你”置信度 100.0%、边写边识别、exact-only、结束标记 |

## 5. GUI 自测

`hwr_gui.exe --self-test build\ucrt64\hwr_gui_selftest.log`（隐藏窗口，发送真实 `WM_LBUTTONDOWN/WM_MOUSEMOVE/WM_LBUTTONUP` 与按钮点击消息）：**22 项检查全部 PASS**。

```text
hwr GUI self-test (WM_LBUTTONDOWN/MOUSEMOVE/LBUTTONUP strokes + engine)
PASS input box is a native EDIT control
PASS EDIT control is a child of the main window
PASS mouse drawing of 中 produces 4 strokes
PASS drawing 中 leads with complete 中 (4/4 strokes)
PASS exact stroke template scores above 0.9 confidence
PASS clicking first candidate inserts 中 into EDIT
PASS candidate commit clears pad and candidates
PASS mouse drawing of 国 produces 8 strokes
PASS drawing 国 leads with complete 国
PASS second candidate commit appends 国 after 中 in EDIT
PASS two partial strokes are recorded
PASS partial recognition matches 2 input strokes
PASS after 2 strokes of 中, partial shape leads with 口 (2 input strokes, 3-stroke template)
PASS undo removes one stroke and re-recognizes
PASS clear button empties pad and candidates
PASS sample button loads template strokes for 中 and recognizes it
PASS second sample click loads 国 and recognizes it
PASS recognize button re-runs recognition
PASS clear-text button empties EDIT without touching the pad
PASS clear-text leaves current handwriting intact
PASS undo on empty pad is harmless
PASS EDIT accepts direct text input

SUMMARY checks=22 failures=0
```

预览图 `docs/images/hwr-ui.png` 由 `hwr_gui.exe --screenshot docs\images\hwr-ui.bmp` 离屏渲染（展示载入“国”模板后的状态：候选“国”99.9%，已写 8 笔、模板 8 笔），再用 Pillow 转为 PNG（1160×780）。人工目视确认画面正常。**未做系统级真实鼠标/触控笔手工点击与手写验收。**

## 6. 真实手写图片上的第三方模型探针（补充，不是本引擎管线）

为了解 PP-OCRv6 small 在真实手写字形上的能力，在 Python 中用同一模型文件与 onnxruntime 1.31.1 做了独立探针：

- 样本：公开仓库 `angzhou/anchor` 的 `data/test/`（ICDAR 2013 手写汉字测试集的公开子集，CASIA-HWDB，96×96 灰度 PNG，白墨黑底），通过 jsDelivr 下载。目标 8 个字（中、国、你、好、我、手、道、警）× 前 4 例 = 32 张，成功下载 31 张。
- 预处理：灰度取反（黑墨白底）→ 裁剪到墨迹外接框 → 保持宽高比缩放到高 48 px → 归一化 `[v/127.5-1,1]`（原文 `v/127.5 - 1.0`）→ 复制 3 通道 `[1,3,48,W]`。
- 解码：取输出各类别在时间维的最大概率，排除 blank/unknown，在 18,708 个字典字符中取最大者。

结果：**top1 30/31（96.8%）**。命中：中 4/4、你 4/4、国 4/4、好 4/4、我 4/4、手 3/4、道 4/4、警 4/4；唯一错误：手 → 年（置信度 0.269，第二候选 牛 0.219，真实“手”未进前二）。

**局限**：这是把真实扫描手写图片直接输入模型，验证的是**第三方模型对真实手写形体的能力**；它与本引擎“鼠标/触控笔轨迹→渲染管线”并不等价。真实鼠标手写的准确率、笔画粗细/潦草程度的影响仍需真人实测（本次未完成）。HWDB 图片版权归中国科学院自动化研究所，本仓库未分发这些图片；仓库中的文本与脚本也未包含下载步骤，探针仅作报告记录。

## 7. 演示与基准

`.\build\ucrt64\hwr_cli.exe --demo` 节选（完整输出见程序）：

```text
== hwr 2.0.0 离线手写单字识别演示 ==

[1] 识别后端：PP-OCRv6 small（ONNX Runtime 本地推理）；示例模板库 3500 个汉字、33959 笔

[2] 把内置模板笔迹作为输入（模板已转为图像坐标 y 向下）：
  中（4 笔）→ 首选 中，置信度 100.0%，耗时 8.57 ms
  国（8 笔）→ 首选 国，置信度 100.0%，耗时 6.84 ms
  你（7 笔）→ 首选 你，置信度 100.0%，耗时 6.31 ms
  好（6 笔）→ 首选 好，置信度 100.0%，耗时 6.11 ms
  我（7 笔）→ 首选 我，置信度 100.0%，耗时 6.33 ms
  手（4 笔）→ 首选 手，置信度 100.0%，耗时 5.84 ms
...
[4] 边写边识别（只写“中”的前 2 笔，模型按当前笔迹给出猜测）：
  [1] 口 | confidence=34.4% | distance=0.6561 | 笔画 2/3 | stroke count differs
  [2] 门 | confidence=11.9% | ... | 笔画 2/3 | stroke count differs
  [3] 門 | confidence=5.8% | ... | 笔画 2/0 | no template
...
```

（上面演示耗时是较早一次运行的数值；最终干净构建后 demo 的六字结果仍为首选正确、置信度约 100%，单次耗时以基准与当时运行环境为准。）

`hwr_bench.exe` 最终干净构建运行：

```text
hwr 2.0.0 benchmark — PP-OCRv6 small on ONNX Runtime CPU (results vary by machine)
create+load ONNX Runtime session and PP-OCRv6 model+destroy: 247.566 ms average over 5 runs
sample templates: 3500 characters, 33959 strokes, min=1 max=24

一 (1 stroke)                   6.654 ms/query  (  31 queries, 0.206 s, 10 candidates)
二 (2 strokes)                  6.643 ms/query  (  31 queries, 0.206 s, 10 candidates)
中 (4 strokes)                  6.822 ms/query  (  30 queries, 0.205 s, 10 candidates)
国 (8 strokes)                 13.409 ms/query  (  15 queries, 0.201 s, 10 candidates)
道 (12 strokes)                 8.003 ms/query  (  25 queries, 0.200 s, 10 candidates)
警 (19 strokes)                 7.332 ms/query  (  28 queries, 0.205 s, 10 candidates)
last template (24 strokes)       7.356 ms/query  (  28 queries, 0.206 s, 10 candidates)
```

解读：单次识别耗时与笔画数关系不大（模型始终处理 48×48 输入，主要耗时在固定卷积网络推理）；图像归一化后笔画数只影响渲染/解码的少量开销。引擎创建约 0.2–0.25 s，适合应用启动时创建一次复用到退出。

同逻辑前一次干净构建运行的基准（用于观察墙钟波动）：创建 **204.797 ms**；一 5.447、二 5.397、中 5.770、国 5.940、道 5.937、警 6.256、24 笔模板 9.353 ms/query（约 0.20 s 采样窗口）。最终一次运行的完整输出如下（同样为干净构建，机器负载略高）：

`hwr_quickstart.exe` 输出确认中/国/你/好四个模板首选均为自身、置信度 100.0%（“好”100.0%，“国”distance=0.0002），前 2 笔“中”输出“口、门、門、一、刀”等边写边猜结果。

## 8. 数据完整性与哈希

| 文件 | 长度 | SHA-256 |
|---|---:|---|
| `models/ppocrv6/ppocrv6_small_rec.onnx` | 21,159,378 | `5435fd747c9e0efe15a96d0b378d5bd157e9492ed8fd80edf08f30d02fa24634` |
| `models/ppocrv6/dict_v6.txt` | 74,947 | `b5f2bfe2bdd9448429e3e82b51c789775d9b42f2403d082b00662eb77e401c5d` |
| `third_party/onnxruntime/bin/onnxruntime.dll` | 19,288,928 | `4954a566ecba81adf98668413102bf5ee9fe9f61b098f2412a90b407d1ba53e2` |
| `third_party/onnxruntime/bin/onnxruntime_providers_shared.dll` | 21,816 | `905b1d65bc568cd786330213defcff3ed0736a81dbf4d5ae2e1bd9e2888a0258` |
| `src/hwr_templates.inc`（生成物） | 6,832,786 | `2900855c2942b29d38b637b83c12ca74a1a5df329994701da83218f5716489b5` |
| `tools/build_hwr_templates.py`（v2 翻转 y 轴） | — | `f35108ea64921bab44a606aae15c536723e9bc4d63e74e1932f8be7f0909bb20` |
| `LICENSES/ARPHICPL.TXT` | 6,900 | `5590533436c70f10f2f524ee61456238c290175c6662fbe1c700b5f038a6d328` |
| `LICENSES/APACHE-2.0.txt` | 11,376 | `3840c5c0c61c294264d2dd77b8777be6ddd90121ef4e0e64abcd22edea581d6e` |
| `third_party/onnxruntime/LICENSE` | 1,094 | `c250d6278f0b47a6439fb7592b08b58a55eb9f535aa49a1db63211c3f982b674` |
| `third_party/onnxruntime/ThirdPartyNotices.txt` | 344,457 | `c53a76501ef60db6f865f20599f220761201ac4057683acefdab37d861b86622` |
| `docs/images/hwr-ui.png` | 预览 | 由离屏 BMP 生成，无需固定哈希 |

模型与字典哈希与上游发布一致；模型输出类别数 18710 = 18708 + 2 已在运行时校验。模板生成器 `--check` 返回 0 且输出 `generated files are up to date`。

## 9. 已知问题、限制与未验证项

1. **真实手写准确率未在本项目中以真人鼠标/触控笔采集测量**。GUI 自测是隐藏窗口消息驱动模板轨迹；合成扰动是模板级测试；HWDB 探针是图片直接输入。三者都不能替代真实用户实测。
2. 模板精确识别仍有 52/3500 top1 误判（大多为形近字/简单字），“日/曰”“今/以”等在常用字测试中也会误判；实际手写会更难。
3. 只支持单字与 CJK 字符输出；连笔草书、错笔顺可以工作（模型与笔顺无关），但潦草/多字连写不在支持范围。
4. 置信度是时间维最大 softmax，未校准；候选第 2 名以后常显示 0.0%。
5. 运行时加载仅实现 Windows x64；非 Windows 构建返回 `HWR_ERR_BACKEND`。
6. 引擎依赖约 40 MB 外部第三方资产（DLL + 模型 + 字典）；未内嵌进二进制。
7. 未执行 ASan/UBSan（Windows UCRT64 无对应运行库）；用 GCC `-Wall -Wextra -Wpedantic -Wshadow -Wconversion` 零告警与功能测试覆盖。
8. 第三方许可：PP-OCRv6（Apache-2.0）、ONNX Runtime（MIT + ThirdPartyNotices）、示例模板（Arphic PL）；分发时必须保留相应声明与许可证文本。

## 10. 结论

hwr 2.0 按要求移除了自研识别器，改用开源 PP-OCRv6 small 模型与 ONNX Runtime 完成本地离线手写单字识别，同时修复了 1.0 示例模板 y 轴颠倒的问题。干净构建零告警，CTest 9/9（hwr 单元 5,132 项、CLI 107 项、GUI 22 项）全部通过；模板级 top1 98.5%、top5 99.9%，同一模型在 31 张公开真实手写图片上 top1 30/31。真实鼠标手写的最终体验仍需用户在界面上实测确认。
