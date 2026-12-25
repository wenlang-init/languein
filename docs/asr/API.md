# asr 接口文档 — 公开 C API（1.0.0）

头文件：`include/asr.h`（核心识别与 WAV）、`include/asr_mic.h`（可选麦克风采集，Windows）
静态库：`build/ucrt64/libasr.a`（CMake 别名 `asr::asr`）　语言：C11（可被 C++ 调用）

## 1. 快速接入

```c
#include "asr.h"
#include <stdio.h>

int main(void) {
    asr_engine_t *engine = NULL;
    asr_error_t err = asr_create_ex(NULL, &engine);        /* 自动查找 models/whisper/ggml-small-q5_1.bin */
    if (err != ASR_OK) {
        fprintf(stderr, "asr_create_ex: %s (%d)\n", asr_strerror(err), (int)err);
        return 1;
    }

    asr_wav_t wav;
    err = asr_wav_load_file("audio/asr_demo.wav", &wav);   /* 任意常见采样率的 16-bit PCM WAV */
    if (err != ASR_OK) { fprintf(stderr, "wav: %s (%d)\n", asr_strerror(err), (int)err); asr_destroy(engine); return 1; }

    asr_result_t result;
    err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, NULL, &result);
    if (err == ASR_OK) {
        printf("text: %s  (%.2f s audio, %.2f s inference)\n", result.text, result.audio_seconds, result.inference_seconds);
        asr_result_free(&result);
    }
    asr_wav_free(&wav);
    asr_destroy(engine);
    return 0;
}
```

链接（GCC，静态嵌入 whisper.cpp 与 C++ 运行时）：`g++ app.c build/ucrt64/libasr.a -static -o app.exe`（CMake 中直接 `target_link_libraries(app PRIVATE asr)` 并设置 C++ 链接器；见 `CMakeLists.txt` 的 `asr_prepare_executable`）。

## 2. 常量与错误码

| 宏 | 值 | 说明 |
|---|---|---|
| `ASR_VERSION_STRING` | `"1.0.0"` | 版本 |
| `ASR_VERSION_MAJOR/MINOR/PATCH` | 1 / 0 / 0 | 版本分量 |
| `ASR_SAMPLE_RATE` | 16000 | 模型输入采样率 |
| `ASR_MIN_SAMPLES` | 1600 | 最少采样点数（0.1 s） |
| `ASR_DEFAULT_MODEL_FILE` | `"ggml-small-q5_1.bin"` | 默认自动查找的模型文件名 |
| `ASR_MIC_DEFAULT_MAX_SECONDS` | 60 | 麦克风默认最长录音秒数（asr_mic.h） |
| `ASR_MIC_MAX_SECONDS_LIMIT` | 300 | 麦克风最长录音秒数上限 |
| `ASR_MIC_SAMPLE_RATE` | 16000 | 麦克风固定采样率 |

错误码（`asr_error_t`）：

| 值 | 名称 | 含义 |
|---:|---|---|
| 0 | `ASR_OK` | 成功 |
| -1 | `ASR_ERR_INVALID_ARGUMENT` | 空指针、非法结构大小、负线程数、beam_size 超出 0..8、sample_count > INT_MAX 或 samples==NULL 等 |
| -2 | `ASR_ERR_NO_AUDIO` | 无音频：sample_count 0 或少于 1600（0.1 s）；WAV data 零帧 |
| -3 | `ASR_ERR_INVALID_AUDIO` | 采样含 NaN/Inf；WAV 非 RIFF/WAVE、非 PCM16、截断、不支持等 |
| -5 | `ASR_ERR_NO_MEMORY` | 内存分配失败 |
| -6 | `ASR_ERR_MODEL` | 模型文件缺失、无法加载或 `whisper_init_from_file_with_params` 失败 |
| -8 | `ASR_ERR_TRANSCRIBE` | `whisper_full` 返回非零或片段数异常 |
| -9 | `ASR_ERR_IO` | 文件打不开；麦克风无设备/无法打开/采集错误 |

`asr_strerror(err)` 返回英文可读说明；未知值返回 `"unknown error"`。

## 3. 类型

```c
typedef struct asr_engine asr_engine_t;

typedef struct asr_config {
    uint32_t struct_size;    /* sizeof(asr_config_t) 或 0 */
    const char *model_path;  /* UTF-8；NULL/空串 = 自动查找 */
    int threads;             /* 0 = 自动（1..8）；>0 显式（上限截断到 64）；<0 非法 */
} asr_config_t;

typedef struct asr_options {
    uint32_t struct_size;    /* sizeof(asr_options_t) 或 0；零初始化结构等价默认值 */
    const char *language;    /* NULL/"" = "zh"；"auto" = 自动检测并转写；其他 ISO 代码如 "en" */
    const char *initial_prompt; /* NULL = 内置简体中文提示；"" = 不使用提示词 */
    int beam_size;           /* 0 = 贪心（默认）；1..8 = 束搜索宽度；其他非法 */
    int translate;           /* 非 0 = 翻译为英文 */
    int multi_segment;       /* 非 0 = 允许模型输出多个片段（仍拼接为一个文本） */
} asr_options_t;

typedef struct asr_result {
    char *text;              /* UTF-8，NUL 结尾；由结果拥有 */
    size_t segment_count;    /* 模型输出片段数；静音短路时为 0 */
    int language_id;         /* whisper 语言编号（zh=1, en=0）；静音短路时 -1 */
    double audio_seconds;    /* sample_count / 16000 */
    double inference_seconds;/* 模型推理耗时；静音短路时为 0 */
} asr_result_t;

typedef struct asr_wav {
    float *samples;          /* 16 kHz 单声道 float，由结构拥有 */
    size_t sample_count;
    unsigned source_sample_rate; /* 原始采样率 */
    unsigned source_channels;    /* 原始声道数 */
} asr_wav_t;
```

## 4. 函数参考（核心）

### 版本与初始化

```c
const char *asr_version(void);               /* "1.0.0" */
const char *asr_strerror(asr_error_t error);
void asr_config_init(asr_config_t *config);  /* struct_size=sizeof, model_path=NULL, threads=0 */
void asr_options_init(asr_options_t *options); /* 全部默认值；传 NULL 安全 */
```

### 创建 / 销毁

```c
asr_engine_t *asr_create(void);
asr_error_t asr_create_ex(const asr_config_t *config, asr_engine_t **out_engine);
void asr_destroy(asr_engine_t *engine);
```

- `asr_create()` 等价于默认配置的 `asr_create_ex`，失败返回 `NULL`。
- `config == NULL` 或 `struct_size == 0` 使用默认配置；`out_engine` 不能为 `NULL`，失败时 `*out_engine = NULL`。
- 显式 `model_path`（UTF-8）优先；自动查找顺序见第 6 节。
- 加载时间约 0.1–0.3 秒；一个引擎可反复调用 `asr_recognize_pcm`。`asr_destroy(NULL)` 安全。

### 识别 PCM

```c
asr_error_t asr_recognize_pcm(asr_engine_t *engine, const float *samples, size_t sample_count,
                              const asr_options_t *options, asr_result_t *out);
void asr_result_free(asr_result_t *result);
```

校验顺序与行为：

1. `out` 若非 `NULL` 先清零并设 `language_id = -1`；`engine/out/samples` 任一为 `NULL` → `ASR_ERR_INVALID_ARGUMENT`。
2. `sample_count == 0` 或 `< ASR_MIN_SAMPLES` → `ASR_ERR_NO_AUDIO`；`sample_count > INT_MAX` → `ASR_ERR_INVALID_ARGUMENT`。
3. `options` 非 `NULL` 时校验 `struct_size`（0 或 `sizeof`）与 `beam_size`（0..8），非法 → `ASR_ERR_INVALID_ARGUMENT`；`language` 默认 `"zh"`；`initial_prompt` 默认内置提示。
4. 复制并钳制样本到工作缓冲；含 NaN/Inf → `ASR_ERR_INVALID_AUDIO`。
5. 近静音（峰值 < 0.0008 或 RMS < 0.0003）：返回 `ASR_OK`，`text` 为堆上的空字符串，`segment_count=0`、`language_id=-1`、`inference_seconds=0`、`audio_seconds` 正常。
6. 否则在同一引擎的互斥锁内执行 `whisper_full`，收集各片段文本（按模型输出顺序拼接），规范化空白/中文标点（见设计文档），返回 `ASR_OK`。
7. 成功时 `out->text` 由库分配，必须调用 `asr_result_free(&out)`；该函数释放文本并把结构清零（`language_id=-1`），对已释放结构或 `NULL` 调用安全。失败时 `out` 保持清零状态（`text == NULL`）。
8. **线程**：同一引擎的并发调用由内部 SRW 锁串行化，均安全且各自返回正确结果；不同引擎可并行。不要在调用进行中销毁引擎。

注意：`samples == NULL && sample_count == 0` 仍返回 `ASR_ERR_INVALID_ARGUMENT`；麦克风没有录到数据时请先检查数量再调用，或传入非空数组与 0 数量以得到 `ASR_ERR_NO_AUDIO`。

### WAV 解码

```c
asr_error_t asr_wav_load_memory(const void *data, size_t size, asr_wav_t *out);
asr_error_t asr_wav_load_file(const char *path, asr_wav_t *out);  /* path UTF-8 */
void asr_wav_free(asr_wav_t *wav);
```

- 支持 RIFF/WAVE、16-bit PCM（格式 1 或 EXTENSIBLE PCM 子格式）、1..8 声道、4,000..384,000 Hz；多声道平均混为单声道；非 16 kHz 线性重采样到 16 kHz。
- 失败返回 `ASR_ERR_INVALID_ARGUMENT`（输出指针为 NULL / path 为空）、`ASR_ERR_IO`（文件打不开）、`ASR_ERR_INVALID_AUDIO`（格式/截断）或 `ASR_ERR_NO_AUDIO`（零帧），`out` 清零。
- `asr_wav_free` 释放采样数组并清零结构；传 `NULL` 或已释放结构安全。

## 5. 麦克风辅助 API（`include/asr_mic.h`，仅 Windows 实现）

```c
typedef struct asr_mic asr_mic_t;
asr_error_t asr_mic_start(asr_mic_t **out_mic, int max_seconds, char *errbuf, size_t errcap);
asr_error_t asr_mic_stop(asr_mic_t *mic, float **out_samples, size_t *out_count);
void asr_mic_cancel(asr_mic_t *mic);
unsigned asr_mic_elapsed_ms(const asr_mic_t *mic);
float asr_mic_level(const asr_mic_t *mic);
void asr_samples_free(float *samples);
```

- `asr_mic_start`：打开默认输入设备，`max_seconds <= 0` 使用 60 秒，>300 返回 `ASR_ERR_INVALID_ARGUMENT`；无设备/打开或启动失败返回 `ASR_ERR_IO` 并把中文说明写入 `errbuf`（可为 `NULL`）。返回时录音已开始。
- `asr_mic_stop`：停止并释放 `mic`，返回 16 kHz 单声道 float 采样（可 `ASR_OK` 且 count=0；样本数组由 `asr_samples_free` 释放）。之后可将样本传给 `asr_recognize_pcm`（若 count 为 0 请先处理，或保证 samples 非空）。
- `asr_mic_cancel`：停止并释放，不返回样本；`NULL` 安全。
- `asr_mic_elapsed_ms` / `asr_mic_level`：已录毫秒数；最近 100 ms 的归一化电平（0..1，用于显示）。
- 非 Windows 构建这些函数为桩：`asr_mic_start` 返回 `ASR_ERR_IO`，其余安全空操作。

## 6. 模型查找

`asr_create_ex` 中 `config.model_path` 非空时直接使用该 UTF-8 路径（不存在 → `ASR_ERR_MODEL`）。否则依次：

1. 环境变量 `ASR_WHISPER_MODEL`（设置但不存在 → `ASR_ERR_MODEL`，不回退）。
2. `<exe目录>\models\whisper\ggml-small-q5_1.bin`。
3. `<exe目录>\..\..\models\whisper\...`、`..\..\..\models\whisper\...`（源码树内构建布局）。
4. `<exe目录>\ggml-small-q5_1.bin`；`<%CD%>\models\whisper\...`；`<%CD%>\ggml-small-q5_1.bin`。
5. 编译期源码 `models/whisper` 目录。

Windows 下最终路径经 ANSI 代码页传给 whisper.cpp 的窄字符接口；建议模型路径使用 ASCII 目录名。CMake 已把模型复制到构建目录 `models\whisper\`。

## 7. 完整示例：麦克风录一句并识别

```c
#include "asr.h"
#include "asr_mic.h"
#include <stdio.h>

int main(void) {
    asr_engine_t *engine = NULL;
    asr_mic_t *mic = NULL;
    float *samples = NULL;
    size_t count = 0;
    asr_result_t result;
    char errbuf[256] = {0};
    if (asr_create_ex(NULL, &engine) != ASR_OK) return 1;
    if (asr_mic_start(&mic, 30, errbuf, sizeof(errbuf)) != ASR_OK) {
        fprintf(stderr, "%s\n", errbuf); asr_destroy(engine); return 1;
    }
    printf("按 Enter 停止录音...\n"); (void)getchar();
    if (asr_mic_stop(mic, &samples, &count) != ASR_OK) { asr_destroy(engine); return 1; }
    if (count > 0 && asr_recognize_pcm(engine, samples, count, NULL, &result) == ASR_OK) {
        printf("%s\n", result.text);
        asr_result_free(&result);
    }
    asr_samples_free(samples);
    asr_destroy(engine);
    return 0;
}
```

## 8. 版本与 ABI

- 当前版本 1.0.0，首个 asr API 版本；`asr_config_t`、`asr_options_t` 均以 `struct_size` 开头，后续可向后兼容扩展字段。
- 结构布局按 C 编译器自然对齐；调用方必须使用与库相同版本的 `include/asr.h` 重新编译。
- C++ 调用方包含头文件即可（`extern "C"` 已处理）。
