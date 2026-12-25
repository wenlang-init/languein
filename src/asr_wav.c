/* asr_wav.c — RIFF/WAVE decoding to 16 kHz mono float PCM (our own adapter code). */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "asr.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ASR_WAV_MAX_FILE_BYTES ((size_t)512u * 1024u * 1024u)

static uint16_t asr_le16(const unsigned char *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t asr_le32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

asr_error_t asr_wav_load_memory(const void *data, size_t size, asr_wav_t *out) {
    const unsigned char *bytes = (const unsigned char *)data;
    const unsigned char *fmt = NULL;
    const unsigned char *pcm = NULL;
    size_t fmt_size = 0u, pcm_size = 0u;
    size_t offset;
    unsigned format_tag = 0u, channels = 0u, sample_rate = 0u, bits = 0u;
    size_t frames, i;
    float *mono;

    if (out == NULL) return ASR_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (data == NULL || size < 12u) return ASR_ERR_INVALID_AUDIO;
    if (memcmp(bytes, "RIFF", 4u) != 0 || memcmp(bytes + 8u, "WAVE", 4u) != 0) return ASR_ERR_INVALID_AUDIO;

    offset = 12u;
    while (offset + 8u <= size) {
        const unsigned char *body = bytes + offset + 8u;
        uint32_t chunk_size = asr_le32(bytes + offset + 4u);
        size_t advance;
        if ((size_t)chunk_size > size - (offset + 8u)) return ASR_ERR_INVALID_AUDIO; /* truncated chunk */
        if (memcmp(bytes + offset, "fmt ", 4u) == 0) { fmt = body; fmt_size = (size_t)chunk_size; }
        else if (memcmp(bytes + offset, "data", 4u) == 0) { pcm = body; pcm_size = (size_t)chunk_size; }
        advance = 8u + (size_t)chunk_size + ((size_t)chunk_size & 1u);
        if (advance < 8u || advance > size - offset) break;
        offset += advance;
    }
    if (fmt == NULL || fmt_size < 16u || pcm == NULL) return ASR_ERR_INVALID_AUDIO;
    format_tag = (unsigned)asr_le16(fmt);
    channels = (unsigned)asr_le16(fmt + 2u);
    sample_rate = asr_le32(fmt + 4u);
    bits = (unsigned)asr_le16(fmt + 14u);
    if (format_tag == 0xFFFEu) { /* WAVE_FORMAT_EXTENSIBLE: require PCM sub-format GUID */
        if (fmt_size < 40u || asr_le16(fmt + 24u) != 1u) return ASR_ERR_INVALID_AUDIO;
    } else if (format_tag != 1u) {
        return ASR_ERR_INVALID_AUDIO; /* only uncompressed PCM */
    }
    if (channels < 1u || channels > 8u || bits != 16u || sample_rate < 4000u || sample_rate > 384000u) return ASR_ERR_INVALID_AUDIO;
    frames = pcm_size / ((size_t)channels * 2u);
    if (frames == 0u) return ASR_ERR_NO_AUDIO;

    mono = (float *)malloc(frames * sizeof(float));
    if (mono == NULL) return ASR_ERR_NO_MEMORY;
    for (i = 0u; i < frames; ++i) {
        const unsigned char *frame = pcm + i * (size_t)channels * 2u;
        double sum = 0.0;
        unsigned c;
        for (c = 0u; c < channels; ++c) {
            int16_t s = (int16_t)asr_le16(frame + (size_t)c * 2u);
            sum += (double)s;
        }
        mono[i] = (float)(sum / ((double)channels * 32768.0));
    }

    out->source_sample_rate = sample_rate;
    out->source_channels = channels;
    if (sample_rate == (unsigned)ASR_SAMPLE_RATE) {
        out->samples = mono;
        out->sample_count = frames;
        return ASR_OK;
    }
    {
        size_t target = (size_t)floor(((double)frames * (double)ASR_SAMPLE_RATE) / (double)sample_rate + 0.5);
        float *resampled;
        double step = (double)sample_rate / (double)ASR_SAMPLE_RATE;
        if (target == 0u) target = 1u;
        resampled = (float *)malloc(target * sizeof(float));
        if (resampled == NULL) { free(mono); return ASR_ERR_NO_MEMORY; }
        for (i = 0u; i < target; ++i) {
            double pos = (double)i * step;
            size_t i0 = (size_t)pos;
            size_t i1;
            double frac;
            if (i0 >= frames) i0 = frames - 1u;
            i1 = (i0 + 1u < frames) ? i0 + 1u : i0;
            frac = pos - (double)i0;
            if (frac < 0.0) frac = 0.0;
            if (frac > 1.0) frac = 1.0;
            resampled[i] = (float)((double)mono[i0] * (1.0 - frac) + (double)mono[i1] * frac);
        }
        free(mono);
        out->samples = resampled;
        out->sample_count = target;
    }
    return ASR_OK;
}

static unsigned char *asr_read_file_bytes(const char *path, size_t *out_size) {
    FILE *file;
#ifdef _WIN32
    wchar_t *wide = NULL;
    {
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
        if (n > 0) {
            wide = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
            if (wide != NULL && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, n) > 0) {
                file = _wfopen(wide, L"rb");
            } else {
                file = NULL;
            }
        } else {
            file = NULL;
        }
        free(wide);
    }
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return NULL; }
    {
        long size = ftell(file);
        unsigned char *buffer;
        if (size < 0 || (size_t)size > ASR_WAV_MAX_FILE_BYTES) { fclose(file); return NULL; }
        if (fseek(file, 0, SEEK_SET) != 0) { fclose(file); return NULL; }
        buffer = (unsigned char *)malloc((size_t)size + 1u);
        if (buffer == NULL) { fclose(file); return NULL; }
        if (size > 0 && fread(buffer, 1u, (size_t)size, file) != (size_t)size) { free(buffer); fclose(file); return NULL; }
        fclose(file);
        *out_size = (size_t)size;
        return buffer;
    }
}

asr_error_t asr_wav_load_file(const char *path, asr_wav_t *out) {
    unsigned char *bytes;
    size_t size = 0u;
    asr_error_t err;
    if (out == NULL) return ASR_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (path == NULL || path[0] == '\0') return ASR_ERR_INVALID_ARGUMENT;
    bytes = asr_read_file_bytes(path, &size);
    if (bytes == NULL) return ASR_ERR_IO;
    err = asr_wav_load_memory(bytes, size, out);
    free(bytes);
    return err;
}
