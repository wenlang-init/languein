# Whisper small（q5_1）ggml 模型（运行时资产）

本目录存放 asr 1.0 语音识别引擎使用的第三方语音模型文件（**原样**取自 whisper.cpp 官方模型仓库，未做修改）：

| 文件 | 大小 | 说明 |
|---|---:|---|
| `ggml-small-q5_1.bin` | 190,085,487 字节 | OpenAI Whisper small 的 ggml q5_1 量化模型，供 whisper.cpp 使用 |
| `SHA256SUMS` | — | 模型校验和 |
| `LICENSE-openai-whisper.txt` | 1,063 字节 | OpenAI Whisper 的 MIT 许可证原文 |

- SHA-256：`ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb`
- 下载来源：Hugging Face 仓库 `ggerganov/whisper.cpp` 的 `ggml-small-q5_1.bin`；本机通过 `https://hf-mirror.com/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin` 下载（2026-12-25）。
- 上游模型：OpenAI Whisper（https://github.com/openai/whisper ，MIT License，Copyright (c) 2022 OpenAI）；ggml 量化格式与推理实现来自 whisper.cpp（MIT，Copyright (c) 2023-2026 The ggml authors）。
- 说明：Whisper 原始权重由 OpenAI 以 MIT 许可发布；本目录的 ggml 文件是该权重的社区转换/量化版本，原样转发，不附加任何担保。

## 为什么选 small q5_1

- 相对 tiny：中文听写明显更准（实测 tiny 在较长句子上出现多处错字；small 对 6 段示例语音仅有一处同音字错误，见 `docs/asr/TEST_REPORT.md`）。
- 相对 small 全精度（约 465 MB）：q5_1 约 181 MB，加载约 0.1–0.3 秒，在这台 CPU 上每 2–4 秒语音推理约 2.5–3.5 秒，适合离线桌面语音输入演示。
- 模型是运行时外部文件，不内嵌到静态库或可执行文件；**更换模型无需重新编译**，通过 `asr_config_t.model_path`、CLI `--model` 或环境变量 `ASR_WHISPER_MODEL` 指定任意 whisper.cpp 兼容的 ggml 模型即可（更小/更大、tiny/base/small/medium 等）。

## 运行时查找

`asr_create()` / `asr_create_ex(NULL, ...)` 按以下顺序查找 `ggml-small-q5_1.bin`：

1. 环境变量 `ASR_WHISPER_MODEL`（若设置但文件不存在则直接失败，不回退）。
2. 可执行文件目录的 `models\whisper\`。
3. 可执行文件目录上两级、三级的 `models\whisper\`（源码树内构建布局）。
4. 可执行文件目录自身、当前工作目录的 `models\whisper\` 与自身。
5. 编译期源码 `models/whisper` 绝对路径（开发便利）。

CMake 配置阶段会把本目录模型复制到构建目录 `models/whisper/`，并在 `audio/` 下复制示例 WAV。

## 许可与再分发

再分发本项目的二进制或安装包时，请保留 `models/whisper/` 下的模型、`SHA256SUMS`、`LICENSE-openai-whisper.txt`，以及 `third_party/whisper.cpp/LICENSE` 与根目录 `THIRD_PARTY_NOTICES.md`。
