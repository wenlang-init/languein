/**
 * @file asr_mic.h
 * @brief asr 可选辅助：Windows 默认录音设备采集 16 kHz / 单声道 / 16-bit PCM。
 *
 * 该辅助仅实现 Windows（WinMM waveIn）采集；非 Windows 构建返回 ASR_ERR_IO。
 * 采集在后台设备线程进行，API 调用本身不阻塞；停止后得到可直接交给
 * asr_recognize_pcm 的 float 采样（16 kHz，范围 [-1,1]）。
 */
#ifndef ASR_MIC_H
#define ASR_MIC_H

#include "asr.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 默认最长录音秒数。 */
#define ASR_MIC_DEFAULT_MAX_SECONDS 60
/** 允许的最长录音秒数上限。 */
#define ASR_MIC_MAX_SECONDS_LIMIT 300
/** 录音采样率（固定 16 kHz）。 */
#define ASR_MIC_SAMPLE_RATE 16000

typedef struct asr_mic asr_mic_t;

/**
 * 打开默认输入设备并开始采集。max_seconds <= 0 使用默认 60 秒；超过 300 视为非法。
 * out_mic 不能为 NULL；失败时 *out_mic = NULL，errbuf（若提供）写入中文错误说明。
 * 返回 ASR_ERR_IO（无设备/无法打开/采集设备错误）、ASR_ERR_INVALID_ARGUMENT、
 * ASR_ERR_NO_MEMORY。
 */
asr_error_t asr_mic_start(asr_mic_t **out_mic, int max_seconds, char *errbuf, size_t errcap);
/**
 * 停止录音并返回转换后的 float 采样（malloc 分配，调用方用 asr_samples_free 释放）。
 * *out_samples 与 *out_count 不能为 NULL；即使未录到数据也可能返回 ASR_OK 且 count=0
 * （随后调用 asr_recognize_pcm 会返回 ASR_ERR_NO_AUDIO）。操作后 mic 被释放。
 */
asr_error_t asr_mic_stop(asr_mic_t *mic, float **out_samples, size_t *out_count);
/** 取消录音并释放 mic，不输出采样；传 NULL 安全。 */
void asr_mic_cancel(asr_mic_t *mic);
/** 已录音毫秒数；mic 为 NULL 返回 0。 */
unsigned asr_mic_elapsed_ms(const asr_mic_t *mic);
/** 最近约 100 ms 的归一化 RMS 电平（0..1），用于波形/电平显示；mic 为 NULL 或未开始返回 0。 */
float asr_mic_level(const asr_mic_t *mic);
/** 释放 asr_mic_stop 返回的采样数组；传 NULL 安全。 */
void asr_samples_free(float *samples);

#ifdef __cplusplus
}
#endif

#endif /* ASR_MIC_H */
