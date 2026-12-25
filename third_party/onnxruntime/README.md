# ONNX Runtime 1.31.1（C API 运行库）

本目录是 hwr 2.0 识别后端使用的开源推理运行时 ONNX Runtime，**原样**转发以下文件：

| 文件 | 来源 | 大小 | SHA-256 |
|---|---|---:|---|
| `bin/onnxruntime.dll` | PyPI wheel `onnxruntime-1.31.1-cp314-cp314-win_amd64.whl` 内 `onnxruntime/capi/onnxruntime.dll` | 19,288,928 | `4954a566ecba81adf98668413102bf5ee9fe9f61b098f2412a90b407d1ba53e2` |
| `bin/onnxruntime_providers_shared.dll` | 同一 wheel 的 `onnxruntime/capi/` | 21,816 | `905b1d65bc568cd786330213defcff3ed0736a81dbf4d5ae2e1bd9e2888a0258` |
| `include/onnxruntime_c_api.h` | 上游 GitHub tag `v1.31.1` 的 `include/onnxruntime/core/session/onnxruntime_c_api.h` | 422,790 | `43d584f596ef66820421317df32a79a95fc1d39ee46cb3971a870c08d8ba4baa` |
| `include/onnxruntime_ep_c_api.h` | 同一 tag 的 `include/onnxruntime/core/session/onnxruntime_ep_c_api.h` | 165,249 | `b64036772115dbc6f06a900487ce22d34e862100db03e2ad62210758e27a19b2` |
| `include/onnxruntime_error_code.h` | 同一 tag 的 `include/onnxruntime/core/session/onnxruntime_error_code.h` | 2,775 | `5ce3b054e798eced8d14f5b86e98692fd33470463f96194ce0700a2d53dd8721` |
| `include/onnxruntime_float16.h` | 同一 tag 的 `include/onnxruntime/core/session/onnxruntime_float16.h` | 17,991 | `88b242845d25981633a0bbd1c148e273cf8bfb016ea3f57c4af41a06530f72b0` |
| `LICENSE` | wheel 内 `onnxruntime/LICENSE`（MIT） | 1,094 | `c250d6278f0b47a6439fb7592b08b58a55eb9f535aa49a1db63211c3f982b674` |
| `ThirdPartyNotices.txt` | wheel 内 `onnxruntime/ThirdPartyNotices.txt` | 344,457 | `c53a76501ef60db6f865f20599f220761201ac4057683acefdab37d861b86622` |

- 上游项目：https://github.com/microsoft/onnxruntime （MIT License，Copyright (c) Microsoft Corporation）。
- 选用的头文件版本为 `v1.31.1`（`ORT_API_VERSION` 为 31），与 wheel 内运行库版本一致。
- hwr **不静态链接** ONNX Runtime：`src/hwr_ort.c` 在运行时用 `LoadLibraryW` 加载 `onnxruntime.dll` 并取 `OrtGetApiBase`，因此以 MIT 许可转发运行库及其第三方声明即可；`ThirdPartyNotices.txt` 必须随二进制再分发保留。
- 构建脚本（CMake）在配置阶段把两个 DLL 复制到构建目录 `build/ucrt64/`。可用环境变量 `HWR_ORT_DLL` 或 `hwr_config_t.runtime_path` 指定其他路径。
- 当前仅验证 Windows x64（UCRT64 GCC）动态加载；其他平台需自行实现同等加载逻辑。
- 版本说明：`VERSION` 文件记录上游版本与 API 版本。
