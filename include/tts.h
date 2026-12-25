/**
 * @file tts.h
 * @brief tts 1.0 — 文字转语音（TTS）输出公开 C API（C11）。
 *
 * 后端：Windows 内置语音合成引擎（SAPI 5，COM 接口 ISpVoice），属于操作系统组件，
 * 离线运行、无需联网；默认自动选择已安装的简体中文语音（本机为 Microsoft Huihui Desktop）。
 * 仅 Windows 实现；其他平台的桩函数返回 TTS_ERR_NOT_AVAILABLE。
 *
 * 线程模型：SAPI 语音对象是单元线程（STA）COM 对象，必须在创建引擎的同一线程调用
 * tts_speak / tts_stop / tts_save_wav / tts_is_speaking 等；GUI 在界面线程调用。
 */
#ifndef TTS_H
#define TTS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TTS_VERSION_MAJOR 1
#define TTS_VERSION_MINOR 0
#define TTS_VERSION_PATCH 0
#define TTS_VERSION_STRING "1.0.0"

/** tts_save_wav 输出的固定 WAV 格式：16 kHz、单声道、16-bit PCM。 */
#define TTS_WAV_SAMPLE_RATE 16000u

typedef struct tts_engine tts_engine_t;

/** API 返回码：0 成功，负数为失败。 */
typedef enum tts_error {
    TTS_OK = 0,
    /** 空指针、非法结构大小、空文本、非法语速/音量、未知标志等。 */
    TTS_ERR_INVALID_ARGUMENT = -1,
    TTS_ERR_NO_MEMORY = -5,
    /** SAPI 不可用、COM 初始化失败、创建语音对象失败或系统未安装任何语音。 */
    TTS_ERR_NOT_AVAILABLE = -9,
    /** SAPI Speak/SetOutput/SetVoice 等调用返回失败。 */
    TTS_ERR_SYNTHESIS = -10,
    /** 指定的 voice_name 未匹配到已安装语音。 */
    TTS_ERR_VOICE_NOT_FOUND = -11,
    /** 无法创建/写入 WAV 文件。 */
    TTS_ERR_IO = -12
} tts_error_t;

/** tts_speak 的可选标志。 */
typedef enum tts_speak_flag {
    /** 同步朗读：阻塞到语音读完。 */
    TTS_SPEAK_SYNC = 0u,
    /** 异步朗读：立即返回，系统在后台播放；可用 tts_is_speaking 查询，tts_stop 停止。 */
    TTS_SPEAK_ASYNC = 1u << 0
} tts_speak_flag_t;

typedef struct tts_config {
    /** 必须为 sizeof(tts_config_t)；传 0 也按当前版本解释。 */
    uint32_t struct_size;
    /** 语音名称或其中的一段（UTF-8，如 "Huihui"、"Zira"、完整描述）；NULL/空串 = 自动选简体中文语音，否则第一个可用语音。 */
    const char *voice_name;
    /** 语速 -10..10（0 为正常；零初始化配置取 0）。 */
    int rate;
    /** 音量：1..100；0 表示使用默认 100（零初始化配置按默认处理）；>100 非法。 */
    int volume;
} tts_config_t;

/** 引擎信息。 */
typedef struct tts_info {
    /** 当前语音的完整描述（UTF-8，如 "Microsoft Huihui Desktop - Chinese (Simplified)"）。 */
    char voice_name[160];
    /** 当前语速 -10..10。 */
    int rate;
    /** 当前音量 0..100。 */
    int volume;
    /** 1 = 正在朗读（SAPI 报告 speaking 状态）；0 = 空闲。 */
    int speaking;
} tts_info_t;

/** 返回语义化版本字符串，例如 "1.0.0"。 */
const char *tts_version(void);
/** 返回错误码的可读英文说明；未知错误码返回 "unknown error"。 */
const char *tts_strerror(tts_error_t error);
/** 填充默认配置：voice_name=NULL（自动选中文）、rate=0、volume=100。 */
void tts_config_init(tts_config_t *config);

/** 使用默认配置创建 TTS 引擎（自动选择简体中文语音）；失败返回 NULL。 */
tts_engine_t *tts_create(void);
/**
 * 按配置创建 TTS 引擎并初始化 SAPI 语音对象、选择语音、应用语速/音量。
 * config 为 NULL 或 struct_size == 0 使用默认值；out_engine 不能为 NULL。
 * 失败返回 TTS_ERR_INVALID_ARGUMENT / TTS_ERR_NO_MEMORY / TTS_ERR_NOT_AVAILABLE /
 * TTS_ERR_VOICE_NOT_FOUND / TTS_ERR_SYNTHESIS，*out_engine = NULL。
 */
tts_error_t tts_create_ex(const tts_config_t *config, tts_engine_t **out_engine);
/** 停止当前朗读并释放引擎；传 NULL 安全。 */
void tts_destroy(tts_engine_t *engine);

/**
 * 朗读 UTF-8 文本。flags 可为 0（同步）或 TTS_SPEAK_ASYNC（异步）。
 * 每次调用先清空之前排队/正在播放的内容（SVSFPurgeBeforeSpeak）。
 * engine/text 为 NULL 或文本为空 → TTS_ERR_INVALID_ARGUMENT；未知 flags 同样非法。
 * 文本非法 UTF-8 → TTS_ERR_INVALID_ARGUMENT；SAPI 失败 → TTS_ERR_SYNTHESIS。
 */
tts_error_t tts_speak(tts_engine_t *engine, const char *text, uint32_t flags);
/** 立即停止当前朗读并清除队列；engine 为 NULL → TTS_ERR_INVALID_ARGUMENT。 */
tts_error_t tts_stop(tts_engine_t *engine);
/** 返回 1 表示 SAPI 正在朗读，0 表示空闲/未知；engine 为 NULL 返回 0。 */
int tts_is_speaking(const tts_engine_t *engine);
/** 设置语速 -10..10；超出范围返回 TTS_ERR_INVALID_ARGUMENT。 */
tts_error_t tts_set_rate(tts_engine_t *engine, int rate);
/** 设置音量 0..100；超出范围返回 TTS_ERR_INVALID_ARGUMENT。 */
tts_error_t tts_set_volume(tts_engine_t *engine, int volume);
/** 读取当前语音描述、语速、音量与是否正在朗读。 */
tts_error_t tts_get_info(const tts_engine_t *engine, tts_info_t *out);

/**
 * 把文本合成为 WAV 文件（16 kHz、单声道、16-bit PCM），不经过扬声器；适合测试、导出与离线生成语音。
 * text 为空或 path 为 NULL/空 → TTS_ERR_INVALID_ARGUMENT；
 * 无法绑定/关闭输出文件 → TTS_ERR_IO；SAPI 合成失败 → TTS_ERR_SYNTHESIS。
 * 合成后恢复默认音频输出。
 */
tts_error_t tts_save_wav(tts_engine_t *engine, const char *text, const char *path);

#ifdef __cplusplus
}
#endif

#endif /* TTS_H */
