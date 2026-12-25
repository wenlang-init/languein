# 第三方组件与数据声明

手写引擎 hwr 2.0 的识别能力来自开源第三方模型与推理运行时；本项目不包含自研识别模型。

语音输入引擎 asr 1.0 的语音识别能力来自开源第三方库 whisper.cpp 及其 ggml Whisper 模型；本项目不包含自研语音识别模型。

## whisper.cpp v1.9.6（MIT License）

- 使用内容：`third_party/whisper.cpp/` 中内嵌的开源 whisper.cpp v1.9.6 源码子集（`src/`、`include/whisper.h`、`ggml/` CPU 后端等，未修改任何上游源码），编译为静态库 `whisper` 与 `ggml` 并链接进 asr 库与示例程序。
- 上游项目：https://github.com/ggml-org/whisper.cpp ；版权：Copyright (c) 2023-2026 The ggml authors；许可证全文：`third_party/whisper.cpp/LICENSE`（MIT License）。
- 来源归档、文件哈希、裁剪范围与构建选项见 `third_party/whisper.cpp/PROVENANCE.md`。再分发时请保留 `LICENSE`、`AUTHORS` 与本声明。

## OpenAI Whisper small 模型（ggml q5_1，MIT License）

- 使用内容：`models/whisper/ggml-small-q5_1.bin`（190,085,487 字节，SHA-256 `ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb`），取自 Hugging Face 仓库 `ggerganov/whisper.cpp`，是 OpenAI Whisper small 权重的 ggml q5_1 量化版本，原样转发、未修改。
- 上游模型：OpenAI Whisper（https://github.com/openai/whisper ，MIT License，Copyright (c) 2022 OpenAI）；许可证全文见 `models/whisper/LICENSE-openai-whisper.txt`；模型卡、哈希与说明见 `models/whisper/README.md`。
- 无担保：模型按“现状”提供，不附带任何明示或默示担保。再分发时请保留 `models/whisper/` 下的模型、许可证、校验和与本声明。

## 示例语音 WAV（本项目合成）

- `audio/*.wav` 由本项目使用 Windows 自带 System.Speech 语音合成（Microsoft Huihui Desktop，zh-CN）生成，用于演示与自动化测试；不属于第三方素材，可随项目按根目录 `LICENSE`（MIT）再分发。

## PP-OCRv6 small 文字识别模型与字典（Apache License 2.0）

- 使用内容：`models/ppocrv6/ppocrv6_small_rec.onnx`（Hugging Face `PaddlePaddle/PP-OCRv6_small_rec_onnx` 的 `inference.onnx`，原样重命名）与 `models/ppocrv6/dict_v6.txt`（PaddleOCR `ppocr/utils/dict/ppocrv6_dict.txt`，18,708 条，原样）。
- 上游项目：https://github.com/PaddlePaddle/PaddleOCR ；模型卡原文见 `models/ppocrv6/MODEL_CARD.md`，来源、哈希与接口说明见 `models/ppocrv6/README.md` 与 `SHA256SUMS`。
- 许可证：Apache License 2.0；许可证全文保存在 `LICENSES/APACHE-2.0.txt`（取自 PaddleOCR 仓库 `LICENSE`）。
- 本项目的使用方式：由 ONNX Runtime 加载未修改的 ONNX 模型；hwr 只负责把笔画渲染成灰度图并按模型输出解码候选。模型与字典不适用本项目根目录的 MIT 许可，再分发时须保留本声明、`LICENSES/APACHE-2.0.txt` 及模型目录内的上游声明。
- 无担保：模型按“现状”提供，不附带任何明示或默示担保。

## ONNX Runtime 1.31.1（MIT License）

- 使用内容：`third_party/onnxruntime/bin/onnxruntime.dll` 与 `onnxruntime_providers_shared.dll`（PyPI wheel `onnxruntime-1.31.1-cp314-cp314-win_amd64.whl` 内原样文件）；`include/` 下四个 C API 头文件（GitHub tag `v1.31.1` 原样文件）。
- 上游项目：https://github.com/microsoft/onnxruntime ；版权：Copyright (c) Microsoft Corporation；许可证全文：`third_party/onnxruntime/LICENSE`（MIT）与 `ThirdPartyNotices.txt`（Microsoft 随包提供的第三方声明，再分发时须保留）。
- 版本、文件哈希与动态加载方式见 `third_party/onnxruntime/README.md` 与 `VERSION`。本项目仅在运行时动态加载该库，未修改其代码或二进制。

## hanzi-writer-data 2.0.1 笔画模板数据（Arphic Public License）

- 使用内容：`hanzi-writer-data` 2.0.1 每个汉字 JSON 的 `medians`（笔画中心线采样点），用于生成**示例笔迹、模板查询与笔画数提示**用的 `src/hwr_templates.inc`；这些模板不参与识别模型的训练或推理排序。
- 上游仓库：https://github.com/chanind/hanzi-writer-data ；数据源自 Make Me a Hanzi（https://github.com/skishore/makemeahanzi ），最终来自 Arphic 字体（AR PL Mingti2L Big5 / KaitiM Big5 / SungtiL GB / KaitiM GB）。
- 许可证：Arphic Public License；许可证全文原样保存在 `LICENSES/ARPHICPL.TXT`（与上游包内文件逐字节一致，SHA-256 `5590533436c70f10f2f524ee61456238c290175c6662fbe1c700b5f038a6d328`）。
- 修改声明（Arphic Public License 第 2a 条）：生成文件 `src/hwr_templates.inc` 由 `tools/build_hwr_templates.py` 于 2026-12-25 生成（v2 修正版，SHA-256 `2900855c2942b29d38b637b83c12ca74a1a5df329994701da83218f5716489b5`），对原始数据做了以下修改：仅保留 `data/char_whitelist_l1.txt` 的 3,500 个一级字；将每个字的笔画中心线按外接框中心与最大边归一化到单位方框（保持宽高比）；**将源数据的 y 轴向上坐标（原点在左下）翻转为图像坐标（y 向下）**，使模板与手写轨迹方向一致；每笔按弧长重采样为 16 个点；坐标四舍五入量化为 uint8（0..255）；按“笔画数、码点”排序记录。
- 再分发：`src/hwr_templates.inc` 作为上述数据的修改版本，按 Arphic Public License 提供，无任何担保；修改后的数据源（生成脚本、白名单、原始上游地址）随项目一同提供。`LICENSES/ARPHICPL.TXT` 必须随再分发保留且不得修改。
- 本项目的 C 引擎代码、GUI/CLI、测试与文档是独立作品，不因聚合该数据而适用 Arphic Public License，仍按根目录 `LICENSE`（MIT）发布。

## @pinyin-pro/data 1.3.1（MIT）

- 使用内容：`complete.json` 中的词语、带调拼音与权重；经过筛选、去调、合并后嵌入 `src/lexicon_embed.inc`，供 pinyin9 与 t26 使用（hwr 不使用）。
- 版权：Copyright (c) 2024 Chinese-Data。
- 许可证全文：`LICENSES/pinyin-pro-data-MIT.txt`。
- 上游仓库：https://github.com/chinese-data/pinyin-pro-data 。

## 《通用规范汉字表》一级字表（3,500 字）

- 使用内容：作为拼音词库过滤与 hwr 示例模板的汉字白名单，保存在 `data/char_whitelist_l1.txt`。
- 文件取自 https://github.com/shengdoushi/common-standard-chinese-characters-table 的 `level-1.txt`；原仓库未附许可证。字表内容来自国务院 2013 年公布的规范性文件，本项目仅作事实性筛选清单使用。

## Windows SAPI 5 语音合成（系统组件，不随仓库分发）

- 使用位置：`tts` 库（`src/tts.c`）通过系统 COM 接口 `ISpVoice` / `ISpStream` 调用 Windows 自带的 Speech API（SAPI 5）完成文字朗读与 WAV 导出；`softkbd.exe` 的“朗读文本 / 停止朗读”按钮使用该库。
- 本项目只包含自己编写的 COM 调用封装代码，**没有**复制、内嵌或再分发 Microsoft 的 SAPI 二进制、头文件实现或语音包；运行时由目标 Windows 系统提供 `sapi.dll` 与已安装的语音（本机为 `Microsoft Huihui Desktop - Chinese (Simplified)`）。
- SAPI 与各语音引擎属于 Windows 操作系统/第三方组件，受其各自的许可条款约束；本项目不授予任何 Microsoft 组件或语音数据的权利。在没有可用/已授权中文语音的系统上，朗读功能不可用或效果不同。
- `Windows` 是 Microsoft 的商标；此处仅用于说明兼容的系统接口。

## 本项目的原创部分

- C 源码（含 hwr 的笔画渲染、ONNX Runtime 调用适配与候选解码）、公开头文件、工具、测试以及 `data/curated.tsv` 中人工补充词条，按项目根目录 `LICENSE`（MIT）发布；`src/hwr_templates.inc` 属于上节所述 Arphic 数据派生作品，`models/ppocrv6/` 与 `third_party/onnxruntime/` 属于各自上游作品，均不在此列。
- 对上游数据的选择、清洗、归一化与人工补充不改变上游数据的许可；再分发时请保留本声明、`LICENSES/` 下的相关许可证以及第三方目录内的声明文件。
