# PP-OCRv6 small 手写识别模型（运行时资产）

本目录存放 hwr 2.0 识别后端使用的第三方模型文件，均**原样**取自 PaddleOCR 官方发布，未做修改。

| 文件 | 大小 | SHA-256 | 说明 |
|---|---:|---|---|
| `ppocrv6_small_rec.onnx` | 21,159,378 字节 | `5435fd747c9e0efe15a96d0b378d5bd157e9492ed8fd80edf08f30d02fa24634` | PP-OCRv6 small 文字识别 ONNX 模型（PaddleOCR） |
| `dict_v6.txt` | 74,947 字节 | `b5f2bfe2bdd9448429e3e82b51c789775d9b42f2403d082b00662eb77e401c5d` | 配套字符字典，18,708 条（按行，UTF-8） |
| `MODEL_CARD.md` | — | — | 上游 Hugging Face 模型卡原文 |
| `SHA256SUMS` | — | — | 两行标准 `sha256sum` 校验值 |

## 来源

- 模型：Hugging Face 仓库 `PaddlePaddle/PP-OCRv6_small_rec_onnx` 的 `inference.onnx`（文件重命名为 `ppocrv6_small_rec.onnx`）；本机通过 `https://hf-mirror.com/PaddlePaddle/PP-OCRv6_small_rec_onnx/resolve/main/inference.onnx` 下载。
- 字典：PaddleOCR 仓库 `ppocr/utils/dict/ppocrv6_dict.txt`（通过 jsDelivr 获取）。
- 上游项目：https://github.com/PaddlePaddle/PaddleOCR ，模型卡标注 `license: apache-2.0`。
- 许可证全文：`LICENSES/APACHE-2.0.txt`（取自 PaddleOCR 仓库 `LICENSE`）。

## 模型接口

- 输入：`x`，形状 `[N, 3, 48, W]`，`float32`，灰度复制到 3 通道并归一化到 `[-1, 1]`；`W` 动态。
- 输出：`fetch_name_0`，形状 `[N, T, 18710]`，每个时间步的 18,710 类概率：`0` 为 CTC blank，`1..18708` 对应字典第 `1..18708` 行，最后一类为 unknown。
- hwr 固定以 `W = 48`、`N = 1` 运行；对每个汉字类别取时间维最大值作为置信度，再按置信度降序返回。

## 运行时查找

`hwr_create()` / `hwr_create_ex(NULL, ...)` 在以下位置按顺序查找两个文件（必须在同一目录）：

1. 环境变量 `HWR_PPOCR_MODEL`（模型）与 `HWR_PPOCR_DICT`（字典）；只设其中一个时，另一个取同目录的默认文件名。
2. 可执行文件目录的 `models\ppocrv6\`。
3. 可执行文件目录上两级、三级的 `models\ppocrv6\`（源码树内构建布局）。
4. 可执行文件目录自身、当前工作目录的 `models\ppocrv6\` 与自身。
5. 编译时的源码 `models/ppocrv6` 绝对路径（开发便利，仅本机构建有效）。

CMake 配置阶段会把本目录的 `.onnx` 与 `dict_v6.txt` 复制到构建目录 `models/ppocrv6/`，因此正常构建后无需设置环境变量。

## 更新模型

1. 替换 `ppocrv6_small_rec.onnx` 与 `dict_v6.txt`，更新 `SHA256SUMS` 与本文件。
2. 重新运行 CMake 配置（`build_ucrt64.ps1` 或 `cmake -S . -B build/ucrt64`）以复制新资产到构建目录。
3. 模型输出类别数必须等于 `字典条目数 + 2`；输入必须仍为 `[N, 3, 48, W]`。不满足时 `hwr_create_ex` 返回 `HWR_ERR_MODEL`。
4. 运行 `hwr_tests.exe`、`test_hwr_cli.py` 与 `hwr_gui.exe --self-test` 验证。

## 许可与免责

PP-OCRv6 模型与字典由 PaddleOCR 项目按 Apache License 2.0 提供；本目录仅原样转发，不附加任何担保。再分发本项目的二进制或源码包时，请一并保留本目录文件、`LICENSES/APACHE-2.0.txt` 与根目录 `THIRD_PARTY_NOTICES.md`。
