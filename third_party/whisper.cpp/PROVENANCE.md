# whisper.cpp v1.9.6（内嵌源码子集）— 来源与构建说明

- 上游项目：https://github.com/ggml-org/whisper.cpp （MIT License，Copyright (c) 2023-2026 The ggml authors，见本目录 `LICENSE`）。
- 版本：`v1.9.6`（2026-11-23 发布）；下载归档 `https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/refs/tags/v1.9.6`，10,064,959 字节，SHA-256 `7ab15dc88022d2425ad94dcffd8abbf1b6d7018089b4e48d6b40780738e0b445`。
- 本目录为**内嵌构建所需的源码子集**，未修改任何上游源码：
  - 根目录：`CMakeLists.txt`、`cmake/`、`include/whisper.h`、`src/`（whisper 库）、`LICENSE`、`AUTHORS`、`README.md`；
  - `ggml/`：`CMakeLists.txt`、`cmake/`、`include/`、`src/` 中的核心源码与 `src/ggml-cpu/`（CPU 后端），未包含 CUDA/Metal/Vulkan 等其他后端、示例与测试目录；
  - `bindings/javascript/package-tmpl.json`：仅用于上游 CMake 独立构建时的 `configure_file`，作为子目录构建时不会用到。
  - `LICENSE.openai-whisper.txt`：OpenAI Whisper 的 MIT 许可证（模型权重上游）。
- 关键文件哈希：`src/whisper.cpp` SHA-256 `11a5b65894485c357239d5cdc4bbb407782fadfc9bf23f85927bf8a082957d71`。

## 本项目的构建方式（CMakeLists.txt 中配置）

- `add_subdirectory(third_party/whisper.cpp EXCLUDE_FROM_ALL)`，静态库 `whisper` + `ggml` 系列；
- `WHISPER_BUILD_TESTS=OFF`、`WHISPER_BUILD_EXAMPLES=OFF`、`WHISPER_BUILD_SERVER=OFF`、`WHISPER_BUILD_IS_DEV=OFF`、`BUILD_SHARED_LIBS=OFF`、`GGML_OPENMP=OFF`；
- Windows x64 下启用 `GGML_SSE42/AVX/AVX2/FMA/F16C/BMI2`（`GGML_NATIVE=OFF`），在 CMake 中将 `CMAKE_SYSTEM_PROCESSOR` 设为 `x86_64` 以便 ggml 选择 x86 CPU 后端；
- 通过 `target_compile_options(<third-party target> PRIVATE -w)` 关闭第三方源码的编译告警，本项目自己的代码仍保持 `-Wall -Wextra -Wpedantic -Wshadow -Wconversion`（asr 库）零告警；
- 可执行文件以 C++ 链接器链接并加 `-static`（MinGW），把 libstdc++/libgcc/winpthread 静态链入，分发时只需 exe 与 `models\whisper\`。

## 运行时接口

本项目的 `src/asr_engine.c` 只使用上游公开 C API（`include/whisper.h`）：`whisper_context_default_params`、`whisper_init_from_file_with_params`、`whisper_full_default_params`、`whisper_full`、`whisper_full_n_segments`、`whisper_full_get_segment_text`、`whisper_full_lang_id`、`whisper_lang_id`、`whisper_log_set`、`whisper_free`；未修改或重新实现语音识别算法。
