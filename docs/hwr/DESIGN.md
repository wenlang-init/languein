# hwr 设计文档 — 离线手写单字识别（PP-OCRv6 + ONNX Runtime）

版本：hwr 2.0.0（2026-12-25）

## 1. 目标与定位

hwr 是本项目第三个独立输入引擎：用户在画布上用鼠标、触控笔或手指逐笔写一个汉字，引擎返回按可信度排序的汉字候选。

与 pinyin9、t26 的关系：

- 三个引擎都是独立的 C11 静态库，不共享状态或 API；pinyin9 与 t26 共用拼音词库，hwr 不使用拼音词库。
- hwr 对外仍是同一个 C API 家族（`include/hwr.h`），并提供 CLI、Win32 手写板、快速开始、基准与测试。

**hwr 2.0 不包含自研识别模型。** 识别核心采用开源第三方组件：

| 组件 | 作用 | 许可证 | 位置 |
|---|---|---|---|
| PP-OCRv6 small 文字识别模型（PaddleOCR） | 从笔画渲染出的灰度图识别汉字 | Apache-2.0 | `models/ppocrv6/ppocrv6_small_rec.onnx` |
| PP-OCRv6 字典（PaddleOCR） | 模型输出类别 → UTF-8 字符 | Apache-2.0 | `models/ppocrv6/dict_v6.txt` |
| ONNX Runtime 1.31.1（Microsoft） | 在本地 CPU 上执行 ONNX 模型 | MIT | `third_party/onnxruntime/`（DLL + C API 头文件） |

本项目自己的代码（`src/hwr_ort.c`、`src/hwr_engine.c` 等）只负责：输入校验、把笔画轨迹渲染成模型需要的灰度图、通过 ONNX Runtime C API 调用模型、把输出概率解码为候选、过滤/排序/封装公开 API，以及示例模板和 GUI 交互。

## 2. 为什么从 1.0 重写

hwr 1.0 是自研的笔顺模板匹配器：把所有笔画按外接框归一化后逐笔取 16 个点，与 hanzi-writer-data 的 3,500 字中心线模板按坐标差比较。

实际使用中识别效果很差，原因有两点：

1. **模板方向错误（功能性 bug）**：hanzi-writer-data 的 `medians` 使用 y 轴向上的坐标（原点在左下），而鼠标/触控笔轨迹是 y 轴向下的屏幕坐标。1.0 直接按原始坐标比较与渲染，相当于拿正着的字去匹配上下颠倒的模板；1.0 的测试用同一份模板既当查询又当标准答案，因此没有暴露。2.0 在 `tools/build_hwr_templates.py` 中翻转 y 轴，模板现在是图像坐标（y 向下）。
2. **方法上限**：即使方向正确，刚性坐标差模板匹配对运笔粗细、比例变化、笔画顺序与形变都很敏感，难以达到可用手写输入体验。

按用户要求，2.0 改用开源第三方识别库完成识别，不再自己开发识别模型；自研模板匹配代码已删除，模板只保留为示例笔迹、模板查询与笔画数提示数据。

## 3. 总体架构

```text
        hwr_recognize(engine, strokes, count, options, out)
                              │
                              ▼
                  输入校验（笔画/点数/有限坐标）
                              │
                              ▼
        hwr_render_tensor()：笔画轨迹 → 200×200 灰度画布
                              │  外接框最大边缩放到 160 px、居中
                              │  圆头画笔（半径 4 px）胶囊线段 + 1 px 软边
                              ▼
        双线性缩放 200×200 → 48×48，像素归一化到 [-1,1]
                              │  灰度复制为 3 通道 → float[1,3,48,48]
                              ▼
        ONNX Runtime OrtApi::Run()  ──►  PP-OCRv6 small (.onnx，只读)
                              │
                              ▼
               输出 float[1,T,18710]（每时间步类别概率）
                              │  对每个类别取时间维最大值
                              ▼
        解码：跳过 blank(0) 与 unknown(18709)，字典 18708 条
                              │  只保留 CJK 汉字，应用 EXACT_STROKES_ONLY 过滤
                              ▼
        按 score 降序排序 → 取前 max_candidates 个 → 填模板笔画信息
                              ▼
                        hwr_candidates_t
```

引擎对象同时持有：

- 一个 `HwrBackend`（ONNX Runtime 会话、模型 I/O 名称、字典表）；
- 3,500 字示例模板统计（用于 `hwr_get_stats`、`hwr_template_*`、GUI“示例笔迹”等）。

## 4. 第三方模型与运行时

### 4.1 PP-OCRv6 small 模型

- 来源：Hugging Face `PaddlePaddle/PP-OCRv6_small_rec_onnx` 的 `inference.onnx`，原样重命名为 `ppocrv6_small_rec.onnx`（21,159,378 字节，SHA-256 `5435fd747c9e0efe15a96d0b378d5bd157e9492ed8fd80edf08f30d02fa24634`）。
- 字典：`ppocrv6_dict.txt`，18,708 条（74,947 字节，SHA-256 `b5f2bfe2bdd9448429e3e82b51c789775d9b42f2403d082b00662eb77e401c5d`）。
- 输入 `x`：`[N,3,48,W]` float32，batch 与宽度动态，高度必须为 48；灰度图复制到 3 通道并缩放到 `[-1,1]`。
- 输出 `fetch_name_0`：`[N,T,18710]` float32，每一时间步给出 18,710 类 softmax 概率。类别 0 为 CTC blank，类别 1..18708 对应字典第 1..18708 行，类别 18709 为 unknown。本引擎固定 `N=1, W=48`，因此输出为 `[1,T,18710]`（模板输入时通常 `T=6`）。
- 原模型用于文字行识别；单字手写输入时，把整幅单字图送入模型并读取各汉字类别在时间维上的最大概率作为置信度，是参考其公开用法后的轻量适配，不修改模型权重。

### 4.2 ONNX Runtime

- 版本 1.31.1（`ORT_API_VERSION=31`），DLL 来自 PyPI wheel `onnxruntime-1.31.1-cp314-cp314-win_amd64.whl`，头文件来自 GitHub tag `v1.31.1`。
- 不静态链接、不导入 lib：`src/hwr_ort.c` 在运行时 `LoadLibraryW` 加载 `onnxruntime.dll`，取 `OrtGetApiBase` 后调用 `GetApi(ORT_API_VERSION)`。
- 创建时校验模型接口：输入数/output 数均为 1、输入 rank 4 且通道 3/高 48、输出 rank 3 且最后一维等于 `字典数+2`；不符返回 `HWR_ERR_MODEL`。
- 运行时会话创建耗时约 0.2–0.25 s；典型单次识别约 5–14 ms（见测试报告基准）。

## 5. 笔画渲染（`src/hwr_ort.c`）

模型是图像分类/识别模型，不直接接收点序列，因此渲染质量决定输入是否接近模型训练分布。参数集中在 `hwr_ort.c` 顶部：

| 常量 | 值 | 含义 |
|---|---:|---|
| `HWR_CANVAS` | 200 | 中间灰度画布边长（px） |
| `HWR_INK_SPAN` | 160.0 | 笔迹外接框最大边映射到的像素长度 |
| `HWR_PEN_RADIUS` | 4.0 | 画笔半径（线宽 8 px） |
| `HWR_INPUT_H` / `HWR_INPUT_W` | 48 / 48 | 模型输入高/宽 |

步骤：

1. **输入校验**：1..24 笔、每笔 1..512 点、坐标有限；不满足返回 `HWR_ERR_NO_STROKES` / `TOO_MANY_STROKES` / `INVALID_STROKE`。
2. **归一化**：统计所有点的 `min_x/max_x/min_y/max_y`；`span = max(max_x-min_x, max_y-min_y)`；最大边映射到 160 px，保持宽高比，整组笔迹居中到 200×200 画布。单点或退化输入按中心点处理。这样识别只依赖笔迹形状，对用户在画布上的书写位置和大小不敏感。
3. **画线**：对每一笔的相邻点对（以及单点笔）以半径 4 px 的胶囊体（圆头线段）在白色 255 画布上绘制黑色墨迹；像素覆盖率 `coverage = clamp(radius + 0.5 - distance_to_segment, 0, 1)`，取多次覆盖的最小灰度。重叠笔画自然融合，无接缝。
4. **缩放**：把 200×200 灰度画布按像素中心对齐双线性缩小到 48×48。
5. **归一化与张量**：像素值 `v` 映射为 `v / 127.5 - 1.0`（白底 +1.0、黑墨 -1.0），并复制到 3 个通道，按 NCHW 写入 `float[1,3,48,48]`。

模板输入（`hwr_template_strokes` 返回的 0..1 坐标）与鼠标轨迹使用同一渲染函数，因此 GUI 示例与 CLI `--template` / `--file` 可以直接验证。

## 6. 解码、置信度与候选字段

1. 运行模型得到 `probs[T][C]`，`C=18710`。
2. 对每个允许的类别 `c`（`1 .. C-2`），计算 `score(c) = max_{t} probs[t][c]`。只计算通过过滤条件的类别。
3. 过滤：
   - 跳过 blank(0) 与 unknown(C-1)；
   - 只保留 Unicode CJK 统一表意文字：U+4E00..U+9FFF 与 U+3400..U+4DBF；
   - 若设置 `HWR_QUERY_EXACT_STROKES_ONLY`：只保留在 3,500 字示例模板库中且模板笔画数等于输入笔画数的字符；不在模板库中的字符被排除。
4. 按 `score` 降序排序，同分按字典类别升序；取前 `max_candidates`（默认 10、上限 32）。
5. 填充每个 `hwr_candidate_t`：

| 字段 | 神经后端下的含义 |
|---|---|
| `text` / `codepoint` | 字典中的 UTF-8 单字及其码点 |
| `score` | 模型的置信度 0..1（时间维最大 softmax 概率）；**不是校准过的正确率** |
| `distance` | `1.0 - score`，便于展示与兼容旧字段 |
| `matched_strokes` | 本次输入笔画数 |
| `stroke_count` | 该字在 3,500 字示例模板库中的笔画数；未收录为 0 |
| `complete` | `stroke_count != 0 && stroke_count == matched_strokes`，仅为信息提示，不参与排序 |

注意：模型排序与笔顺无关，也不要求输入笔画数等于标准笔画数；`complete` 不表示“识别正确”。模板笔画数缺失的字（如繁体/扩展字）显示 `stroke_count=0`。

## 7. 示例模板数据（hanzi-writer-data，Arphic PL）

`src/hwr_templates.inc`（6,832,786 字节）由 `tools/build_hwr_templates.py` 生成：

- 取 hanzi-writer-data 2.0.1 的 `medians`，只保留一级字表的 3,500 字（33,959 笔）。
- 每个字按外接框中心与最大边（保持宽高比）归一化到单位方框。
- **y 轴翻转**：源数据 y 向上，生成时改为 `(center_y - y)/span + 0.5`，得到图像坐标（y 向下）。这是对 1.0 bug 的修复。
- 每笔按弧长重采样 16 点，坐标量化 uint8（坐标 0..1，存储 ×255）。
- 按“笔画数、码点”排序。

用途仅限：`hwr_template_text/strokes`、GUI“示例笔迹”、CLI `--template` / `--demo`、快速开始、单元测试的确定性输入、候选的 `stroke_count` 提示。识别不读取这些模板。许可证与修改声明见 `THIRD_PARTY_NOTICES.md`、`LICENSES/ARPHICPL.TXT` 与生成文件头部。

## 8. 运行时查找与错误处理

`hwr_create()` 等价于 `hwr_create_ex(NULL, &engine)`。`hwr_create_ex` 支持自定义模型/字典/运行时路径与线程数；路径为 UTF-8，NULL 表示自动查找。

自动查找顺序（模型与字典必须同目录）：

1. 环境变量 `HWR_PPOCR_MODEL` / `HWR_PPOCR_DICT`（只设一个时另一个取同目录默认文件名）。
2. 可执行文件目录下 `models\ppocrv6\`。
3. 可执行文件目录上两级、三级的 `models\ppocrv6\`（源码树内构建布局）。
4. 可执行文件目录自身、当前工作目录的 `models\ppocrv6\` 与自身。
5. 编译期定义的源码 `models/ppocrv6` 目录。

默认文件名为 `ppocrv6_small_rec.onnx` 与 `dict_v6.txt`。

运行时 DLL：`runtime_path`（若提供）→ 环境变量 `HWR_ORT_DLL` → `LoadLibraryW(L"onnxruntime.dll")` 标准搜索 → 可执行文件目录及其上两级 `third_party\onnxruntime\bin`。

错误码：

- `HWR_ERR_MODEL`（-10）：模型/字典文件找不到、字典格式非法、ONNX Runtime 会话创建失败、模型 I/O 不符或 Run 失败。
- `HWR_ERR_BACKEND`（-9）：找不到可加载的 `onnxruntime.dll`、缺少 `OrtGetApiBase` 或 API 版本不兼容。
- `HWR_ERR_INVALID_ARGUMENT`（-1）：配置/选项结构大小非法、线程数为负、路径参数为空串等。
- 识别阶段错误码与 1.0 相同（`NO_STROKES`、`TOO_MANY_STROKES`、`INVALID_STROKE`、`NO_MEMORY` 等）。

## 9. API、所有权与线程模型

详见 [API.md](API.md)。要点：

- `hwr_engine_t` 不透明；`hwr_create_ex` 创建，`hwr_destroy` 销毁。
- `hwr_recognize` 每次调用在栈上渲染张量并创建临时 `OrtValue`，输出候选数组由函数分配，调用方用 `hwr_candidates_free` 释放。
- ONNX Runtime 会话设计为可被多个线程并发 `Run`；后端没有共享可变状态，`hwr_recognize` 可对同一引擎并发调用。`hwr_destroy` 必须在所有调用结束后进行。
- 大型对象（session、env、DLL、字典、示例模板）只读共享；每个引擎各有自己的 env/session/DLL 引用计数。

## 10. 资源与性能

| 项目 | 量级 |
|---|---|
| 运行时磁盘资产 | 模型 21.2 MB + 字典 75 KB + DLL 19.3 MB（+ 21 KB 辅助 DLL） |
| `libhwr.a` | 约 1.3 MB（含 6.8 MB 源模板，链接后仅保留被引用数据） |
| 引擎创建（含会话加载） | 约 0.20–0.25 s（本机两次运行 5 次平均：204.8 / 247.6 ms） |
| 单次识别 | 约 5–14 ms（本机多次运行范围，单线程请求顺序执行） |
| 每次调用临时内存 | 画布 40 KB（栈）、张量 27 KB（栈）、类别评分数组约 224 KB（堆） |
| 候选输出 | 至多 32 × 72 字节量级，另加分配开销 |

无网络访问、无后台线程、无全局可变状态。

## 11. 测试设计

- **C 单元测试**（`tests/test_hwr.c`）：版本/选项/配置与错误码；模板统计、方向和模板查询边界；输入校验与退化输入；全部 3,500 个模板逐一识别统计 top1/top5；48 个常用字的精确/抖动+仿射/纯仿射/稀疏采样测试；部分笔画与候选不变量（置信度、排序、唯一性、`distance=1-score`、`complete` 一致性）；exact-only 过滤（2 笔共 19 字、4 笔“中”）；笔画顺序反转与单点笔。
- **CLI 黑盒测试**（`tests/test_hwr_cli.py`）：版本/帮助/许可提示，模板输出格式与方向，“三”模板 y 递增检查，内联查询、文件查询、limit、排序；部分笔画与 exact-only；7 个汉字模板识别；反转笔画顺序、缩放平移、抖动输入；非法输入；运行时/模型缺失时的诊断信息；完整演示输出。
- **GUI 自测**（`hwr_gui.exe --self-test`）：通过真实 `WM_LBUTTONDOWN/WM_MOUSEMOVE/WM_LBUTTONUP` 消息沿“中”“国”模板轨迹绘制，检查笔画数、首选、置信度、点击候选上屏、EDIT 内容、部分笔画提示、撤销、清空、示例笔迹、重新识别、清空文本、直接输入等 22 项。它是隐藏窗口加消息驱动，不是物理鼠标手工验收。
- **基准**（`hwr_bench.exe`）：引擎创建耗时与 7 个不同笔画数模板的端到端查询耗时。
- 真实手写模型能力另用 Python/ONNX Runtime 以同一 PP-OCRv6 small 模型对公开 HWDB 测试图片抽样评估（详见测试报告，明确标注其输入为图片而非本引擎笔画）。

## 12. 已知边界与取舍

- 只识别**单个汉字**，不做整词/整句/连写切分；输出过滤为 CJK 汉字，不返回字母、数字、标点。
- 准确率取决于第三方模型。简单字形、形近字（如 日/曰、己/已、未/末）与潦草书写仍可能误判；候选列表提供备选。
- 写了一半就抬笔时，模型按当前笔画猜测（例如“中”的前 2 笔首选“口”），不保证目标字出现在候选中。`HWR_QUERY_EXACT_STROKES_ONLY` 只做模板笔画数过滤，不提高识别准确率。
- `score` 为模型输出的最大时间步 softmax 概率，可能高度自信地出错，未做温度校准或语言模型重排。
- 引擎依赖外部第三方运行时资产（DLL + 模型 + 字典），不再像 1.0 那样只有单个二进制；这是使用开源识别库的必然结果。未在非 Windows 平台实现动态加载。
- 示例模板是 Arphic 许可的字体中心线，与真实手写风格不同；仅用于示例和确定性测试，不要用模板识别率代表真实人群准确率。
- 本次未做系统级真实鼠标/触控笔/触控屏的手工验收与真实用户准确率统计；自动化 GUI 自测使用窗口消息注入模板轨迹，Python 真实图片探针验证的是模型能力。
- 第三方许可义务：PP-OCRv6 模型/字典（Apache-2.0）、ONNX Runtime（MIT 及其第三方声明）、示例模板（Arphic PL）须按 `THIRD_PARTY_NOTICES.md` 随分发保留。

## 13. 可能的扩展方向

- 切换更大的 PP-OCRv6 档位（tiny/medium）或提供配置档位；当前固定默认 small 文件名，可通过 `hwr_config_t.model_path/dict_path` 指定其他兼容模型（输出类别数需与字典匹配）。
- 候选重排：常用字表/语言模型/用户词频融合，缓解形近字误判（当前只做纯模型概率排序）。
- 多字连写：按字分割或改用行识别模型；当前不实现。
- 跨平台运行时加载（POSIX `dlopen`）与模型内嵌资源。
- 将笔画渲染参数（画布、笔宽、缩放）暴露为高级配置。
