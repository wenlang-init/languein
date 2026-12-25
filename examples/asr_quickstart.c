/* asr 最小完整示例：加载 WAV → 16 kHz 单声道 PCM → 调用 asr_recognize_pcm → 打印文本并释放。 */
#include "asr.h"

#include <stdio.h>

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "audio/asr_demo.wav";
    asr_engine_t *engine = NULL;
    asr_error_t err = asr_create_ex(NULL, &engine);
    asr_wav_t wav;
    asr_result_t result;
    if (err != ASR_OK) { fprintf(stderr, "asr_create_ex failed: %s (%d)\n", asr_strerror(err), (int)err); return 1; }
    err = asr_wav_load_file(path, &wav);
    if (err != ASR_OK) { fprintf(stderr, "asr_wav_load_file(%s) failed: %s (%d)\n", path, asr_strerror(err), (int)err); asr_destroy(engine); return 1; }
    printf("asr %s (whisper.cpp): %s, %.2f s, %u Hz %u channel(s)\n", asr_version(), path, (double)wav.sample_count / (double)ASR_SAMPLE_RATE, wav.source_sample_rate, wav.source_channels);
    err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, NULL, &result);
    if (err != ASR_OK) { fprintf(stderr, "recognize failed: %s (%d)\n", asr_strerror(err), (int)err); asr_wav_free(&wav); asr_destroy(engine); return 1; }
    printf("text: %s\n", result.text);
    printf("audio %.2f s, inference %.2f s, segments %zu, language id %d\n", result.audio_seconds, result.inference_seconds, result.segment_count, result.language_id);
    asr_result_free(&result);
    asr_wav_free(&wav);
    asr_destroy(engine);
    return 0;
}
