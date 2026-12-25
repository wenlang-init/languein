/**
 * @file asr.h
 * @brief asr 1.0 — 离线语音输入（语音转文字）引擎公开 C API（C11）。
 *
 * 识别核心为开源第三方库 whisper.cpp（MIT，https://github.com/ggml-org/whisper.cpp），
 * 配合其 ggml 模型文件（默认 ggml-small-q5_1.bin）在本地 CPU 上完成语音识别；
 * 本项目不实现语音识别模型，只负责 WAV/PCM 输入适配、候选结果整理与调用封装。
 *
 * 输入：16 kHz、单声道、float PCM（[-1,1]）或 16-bit PCM WAV 文件。
 * 输出：UTF-8 识别文本（简体中文场景会清理汉字间多余空格并规范标点）。
 *
 * 线程模型：同一引擎的 asr_recognize_pcm 调用会被内部锁串行化（whisper.cpp 的上下文
 * 不支持同一实例并发推理）；不同引擎可并行。所有调用结束后才能销毁引擎。
 */
#ifndef ASR_H
#define ASR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ASR_VERSION_MAJOR 1
#define ASR_VERSION_MINOR 0
#define ASR_VERSION_PATCH 0
#define ASR_VERSION_STRING "1.0.0"

/** 模型输入采样率（Hz）。 */
#define ASR_SAMPLE_RATE 16000
/** 模型识别的最短音频（采样点）：0.1 秒。 */
#define ASR_MIN_SAMPLES 1600u
/** 默认模型文件名（寻找模型时使用）。 */
#define ASR_DEFAULT_MODEL_FILE "ggml-small-q5_1.bin"

typedef struct asr_engine asr_engine_t;

/** API 返回码：0 成功，负数为失败。 */
typedef enum asr_error {
    ASR_OK = 0,
    /** 空指针、非法结构大小、非法选项或样本数超过 INT_MAX 等。 */
    ASR_ERR_INVALID_ARGUMENT = -1,
    /** 没有音频（sample_count == 0 或少于 ASR_MIN_SAMPLES 个采样点）。 */
    ASR_ERR_NO_AUDIO = -2,
    /** 音频/ WAV 数据非法（非有限采样值、格式不支持、文件内容损坏等）。 */
    ASR_ERR_INVALID_AUDIO = -3,
    /** 内存分配失败。 */
    ASR_ERR_NO_MEMORY = -5,
    /** 模型文件缺失、无法加载或初始化失败。 */
    ASR_ERR_MODEL = -6,
    /** 模型推理失败（whisper_full 返回非零）。 */
    ASR_ERR_TRANSCRIBE = -8,
    /** 文件或系统资源错误（无法打开文件、没有可用录音设备等）。 */
    ASR_ERR_IO = -9
} asr_error_t;

/** 引擎创建配置（asr_create_ex 使用）。 */
typedef struct asr_config {
    /** 必须为 sizeof(asr_config_t)；传 0 也按当前版本解释。 */
    uint32_t struct_size;
    /** whisper.cpp ggml 模型文件路径（UTF-8）；NULL 或空串 = 自动查找默认模型。 */
    const char *model_path;
    /** CPU 推理线程数；0 = 自动（1..8 之间），>0 显式指定，<0 非法。 */
    int threads;
} asr_config_t;

/** asr_recognize_pcm 的可选参数。零初始化结构等价于 asr_options_init 后再调用。 */
typedef struct asr_options {
    /** 必须为 sizeof(asr_options_t)；传 0 也按当前版本解释。 */
    uint32_t struct_size;
    /** 语言代码（ISO 639-1）：NULL 或空串默认 "zh"；"auto" 自动检测；其余如 "en"。 */
    const char *language;
    /** 初始提示词（UTF-8）；NULL = 内置简体中文领域提示词；"" = 不使用提示词。 */
    const char *initial_prompt;
    /** 0 = 贪心解码（默认）；1..8 = 指定宽度的束搜索（更慢）。 */
    int beam_size;
    /** 非 0 时把语音翻译为英文（默认 0：按原语言转写）。 */
    int translate;
    /** 非 0 时允许模型输出多个片段（默认 0：作为单个话语处理）。 */
    int multi_segment;
} asr_options_t;

/** 识别结果。使用后调用 asr_result_free 释放。 */
typedef struct asr_result {
    /** UTF-8 文本，NUL 结尾，由结果对象拥有；无语音时可能是空字符串。 */
    char *text;
    /** 模型输出的片段数。 */
    size_t segment_count;
    /** 模型判定/使用的语言编号（whisper 语言 id）；未推理时为 -1。 */
    int language_id;
    /** 输入音频时长（秒）。 */
    double audio_seconds;
    /** 本次推理耗时（秒）；静音短路时为 0。 */
    double inference_seconds;
} asr_result_t;

/** 已解码为 16 kHz 单声道 float PCM 的 WAV 数据；使用后调用 asr_wav_free。 */
typedef struct asr_wav {
    /** float PCM，范围 [-1,1]，16 kHz，单声道；由结构拥有。 */
    float *samples;
    /** 采样点个数（16 kHz 下）。 */
    size_t sample_count;
    /** 原始 WAV 采样率（Hz）。 */
    unsigned source_sample_rate;
    /** 原始 WAV 声道数。 */
    unsigned source_channels;
} asr_wav_t;

/** 返回语义化版本字符串，例如 "1.0.0"。 */
const char *asr_version(void);
/** 返回错误码的可读英文说明；未知错误码返回 "unknown error"。 */
const char *asr_strerror(asr_error_t error);
/** 填充默认配置：model_path=NULL（自动查找）、threads=0（自动）。 */
void asr_config_init(asr_config_t *config);
/** 填充默认选项：language=NULL（zh）、initial_prompt=NULL（内置提示）、beam_size=0、translate=0、multi_segment=0。 */
void asr_options_init(asr_options_t *options);

/**
 * 创建识别引擎（默认配置，自动查找 whisper.cpp 模型）。失败返回 NULL。
 * 典型加载耗时约 0.1–0.3 秒；引擎可复用于多次识别。
 */
asr_engine_t *asr_create(void);
/**
 * 按配置创建引擎。
 * - config == NULL 或 struct_size == 0：默认配置；
 * - out_engine 不能为 NULL；失败时 *out_engine = NULL；
 * - 失败返回 ASR_ERR_INVALID_ARGUMENT / ASR_ERR_MODEL / ASR_ERR_NO_MEMORY。
 * 模型自动查找顺序：环境变量 ASR_WHISPER_MODEL；exe 目录 models\whisper\；
 * exe 目录上两级/三级 models\whisper\；exe 目录自身；当前目录 models\whisper\ 与自身；
 * 编译期源码 models/whisper 目录。
 */
asr_error_t asr_create_ex(const asr_config_t *config, asr_engine_t **out_engine);
/** 销毁引擎并释放模型上下文；传 NULL 安全。必须在所有识别调用结束后进行。 */
void asr_destroy(asr_engine_t *engine);

/**
 * 识别 16 kHz 单声道 float PCM 语音（samples[i] 取值约 [-1,1]）。
 * - engine/out 为 NULL → ASR_ERR_INVALID_ARGUMENT；失败时 out 被清零。
 * - sample_count == 0 或少于 ASR_MIN_SAMPLES(1600，0.1 s) → ASR_ERR_NO_AUDIO；
 * - samples == NULL 或 sample_count > INT_MAX → ASR_ERR_INVALID_ARGUMENT；
 * - 采样值含 NaN/Inf → ASR_ERR_INVALID_AUDIO；超出 [-1,1] 的值会被钳制；
 * - 近似静音（峰值/RMS 过低）直接返回空文本且不运行模型，避免幻觉；
 * - 成功返回 ASR_OK，out->text 由库分配，调用方用 asr_result_free 释放。
 * - 同一引擎的并发调用由内部互斥锁串行化。
 */
asr_error_t asr_recognize_pcm(asr_engine_t *engine, const float *samples, size_t sample_count,
                              const asr_options_t *options, asr_result_t *out);
/** 释放结果文本并清零结构；传 NULL 或已释放结构安全。 */
void asr_result_free(asr_result_t *result);

/**
 * 从内存中的 WAV 文件字节解码音频：支持 RIFF/WAVE、16-bit PCM（格式 1 或 EXTENSIBLE
 * PCM）、单声道或立体声（立体声混合为单声道）；任意常见采样率线性重采样到 16 kHz。
 * 失败返回 ASR_ERR_INVALID_AUDIO / ASR_ERR_NO_AUDIO / ASR_ERR_NO_MEMORY；out 清零。
 */
asr_error_t asr_wav_load_memory(const void *data, size_t size, asr_wav_t *out);
/** 读取并解码 WAV 文件（path 为 UTF-8）；无法打开返回 ASR_ERR_IO。 */
asr_error_t asr_wav_load_file(const char *path, asr_wav_t *out);
/** 释放 asr_wav_t 中的采样内存并清零；传 NULL 或已释放结构安全。 */
void asr_wav_free(asr_wav_t *wav);

#ifdef __cplusplus
}
#endif

#endif /* ASR_H */
