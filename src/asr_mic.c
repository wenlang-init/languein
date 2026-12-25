/* asr_mic.c — optional WinMM microphone capture (16 kHz mono 16-bit PCM) for live voice input. */
#include "asr_mic.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

struct asr_mic {
    HWAVEIN wave;
    WAVEHDR header;
    short *pcm;
    size_t capacity_bytes;
    DWORD start_tick;
    int prepared;
};

static void asr_mic_set_error(char *errbuf, size_t errcap, const char *message) {
    if (errbuf != NULL && errcap > 0u) {
        snprintf(errbuf, errcap, "%s", message);
    }
}

static void asr_mic_release_resources(asr_mic_t *mic, int stop_device) {
    if (mic == NULL) return;
    if (mic->wave != NULL) {
        if (stop_device) {
            waveInStop(mic->wave);
            waveInReset(mic->wave);
        }
        if (mic->prepared) {
            waveInUnprepareHeader(mic->wave, &mic->header, sizeof(WAVEHDR));
            mic->prepared = 0;
        }
        waveInClose(mic->wave);
        mic->wave = NULL;
    }
    free(mic->pcm);
    mic->pcm = NULL;
    free(mic);
}

asr_error_t asr_mic_start(asr_mic_t **out_mic, int max_seconds, char *errbuf, size_t errcap) {
    asr_mic_t *mic;
    WAVEFORMATEX format;
    MMRESULT rc;
    size_t capacity;
    if (out_mic == NULL) return ASR_ERR_INVALID_ARGUMENT;
    *out_mic = NULL;
    if (max_seconds <= 0) max_seconds = ASR_MIC_DEFAULT_MAX_SECONDS;
    if (max_seconds > ASR_MIC_MAX_SECONDS_LIMIT) {
        asr_mic_set_error(errbuf, errcap, "录音时长上限不能超过 300 秒");
        return ASR_ERR_INVALID_ARGUMENT;
    }
    if (waveInGetNumDevs() == 0u) {
        asr_mic_set_error(errbuf, errcap, "未检测到录音设备：请连接麦克风并检查系统声音输入设置。");
        return ASR_ERR_IO;
    }
    mic = (asr_mic_t *)calloc(1u, sizeof(*mic));
    if (mic == NULL) return ASR_ERR_NO_MEMORY;
    capacity = (size_t)max_seconds * (size_t)ASR_MIC_SAMPLE_RATE * 2u;
    mic->pcm = (short *)malloc(capacity);
    if (mic->pcm == NULL) { free(mic); return ASR_ERR_NO_MEMORY; }
    mic->capacity_bytes = capacity;

    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = ASR_MIC_SAMPLE_RATE;
    format.wBitsPerSample = 16;
    format.nBlockAlign = (WORD)(format.nChannels * format.wBitsPerSample / 8u);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    format.cbSize = 0;

    rc = waveInOpen(&mic->wave, WAVE_MAPPER, &format, 0u, 0u, CALLBACK_NULL);
    if (rc != MMSYSERR_NOERROR || mic->wave == NULL) {
        char message[160];
        snprintf(message, sizeof(message), "无法打开录音设备（WinMM 错误码 %u）：请检查麦克风与系统隐私权限。", (unsigned)rc);
        asr_mic_set_error(errbuf, errcap, message);
        free(mic->pcm); free(mic);
        return ASR_ERR_IO;
    }
    memset(&mic->header, 0, sizeof(mic->header));
    mic->header.lpData = (LPSTR)mic->pcm;
    mic->header.dwBufferLength = (DWORD)capacity;
    rc = waveInPrepareHeader(mic->wave, &mic->header, sizeof(WAVEHDR));
    if (rc != MMSYSERR_NOERROR) {
        char message[160];
        snprintf(message, sizeof(message), "无法准备录音缓冲区（WinMM 错误码 %u）。", (unsigned)rc);
        asr_mic_set_error(errbuf, errcap, message);
        asr_mic_release_resources(mic, 1);
        return ASR_ERR_IO;
    }
    mic->prepared = 1;
    rc = waveInAddBuffer(mic->wave, &mic->header, sizeof(WAVEHDR));
    if (rc != MMSYSERR_NOERROR) {
        char message[160];
        snprintf(message, sizeof(message), "无法添加录音缓冲区（WinMM 错误码 %u）。", (unsigned)rc);
        asr_mic_set_error(errbuf, errcap, message);
        asr_mic_release_resources(mic, 1);
        return ASR_ERR_IO;
    }
    rc = waveInStart(mic->wave);
    if (rc != MMSYSERR_NOERROR) {
        char message[160];
        snprintf(message, sizeof(message), "无法开始录音（WinMM 错误码 %u）。", (unsigned)rc);
        asr_mic_set_error(errbuf, errcap, message);
        asr_mic_release_resources(mic, 1);
        return ASR_ERR_IO;
    }
    mic->start_tick = GetTickCount();
    if (errbuf != NULL && errcap > 0u) errbuf[0] = '\0';
    *out_mic = mic;
    return ASR_OK;
}

asr_error_t asr_mic_stop(asr_mic_t *mic, float **out_samples, size_t *out_count) {
    size_t frames, i;
    float *samples;
    if (out_samples == NULL || out_count == NULL) return ASR_ERR_INVALID_ARGUMENT;
    *out_samples = NULL;
    *out_count = 0u;
    if (mic == NULL) return ASR_ERR_INVALID_ARGUMENT;
    if (mic->wave != NULL) {
        waveInStop(mic->wave);
        waveInReset(mic->wave);
    }
    frames = 0u;
    if (mic->pcm != NULL) {
        size_t recorded = (size_t)mic->header.dwBytesRecorded;
        if (recorded > mic->capacity_bytes) recorded = mic->capacity_bytes;
        frames = recorded / 2u;
    }
    samples = frames > 0u ? (float *)malloc(frames * sizeof(float)) : NULL;
    if (frames > 0u && samples == NULL) {
        asr_mic_release_resources(mic, 0);
        return ASR_ERR_NO_MEMORY;
    }
    for (i = 0u; i < frames; ++i) samples[i] = (float)mic->pcm[i] / 32768.0f;
    asr_mic_release_resources(mic, 0);
    *out_samples = samples;
    *out_count = frames;
    return ASR_OK;
}

void asr_mic_cancel(asr_mic_t *mic) {
    if (mic != NULL) asr_mic_release_resources(mic, 1);
}

unsigned asr_mic_elapsed_ms(const asr_mic_t *mic) {
    if (mic == NULL || mic->wave == NULL) return 0u;
    return (unsigned)(GetTickCount() - mic->start_tick);
}

float asr_mic_level(const asr_mic_t *mic) {
    size_t recorded, frames, start, i;
    double sum = 0.0, rms, level;
    if (mic == NULL || mic->pcm == NULL) return 0.0f;
    recorded = (size_t)mic->header.dwBytesRecorded;
    if (recorded > mic->capacity_bytes) recorded = mic->capacity_bytes;
    frames = recorded / 2u;
    if (frames == 0u) return 0.0f;
    start = frames > 1600u ? frames - 1600u : 0u;
    for (i = start; i < frames; ++i) {
        double s = (double)mic->pcm[i] / 32768.0;
        sum += s * s;
    }
    rms = sqrt(sum / (double)(frames - start));
    level = rms * 4.0;
    if (level < 0.0) level = 0.0;
    if (level > 1.0) level = 1.0;
    return (float)level;
}

#else /* !_WIN32 */

struct asr_mic { int unused; };

asr_error_t asr_mic_start(asr_mic_t **out_mic, int max_seconds, char *errbuf, size_t errcap) {
    (void)max_seconds;
    if (out_mic != NULL) *out_mic = NULL;
    if (errbuf != NULL && errcap > 0u) snprintf(errbuf, errcap, "microphone capture is only implemented on Windows");
    return ASR_ERR_IO;
}
asr_error_t asr_mic_stop(asr_mic_t *mic, float **out_samples, size_t *out_count) {
    (void)mic;
    if (out_samples != NULL) *out_samples = NULL;
    if (out_count != NULL) *out_count = 0u;
    return ASR_ERR_IO;
}
void asr_mic_cancel(asr_mic_t *mic) { (void)mic; }
unsigned asr_mic_elapsed_ms(const asr_mic_t *mic) { (void)mic; return 0u; }
float asr_mic_level(const asr_mic_t *mic) { (void)mic; return 0.0f; }
#endif

void asr_samples_free(float *samples) { free(samples); }
