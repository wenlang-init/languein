#include "asr.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now_seconds(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void bench_file(asr_engine_t *engine, const char *path) {
    asr_wav_t wav;
    asr_result_t result;
    asr_error_t err;
    double t0, t1;
    err = asr_wav_load_file(path, &wav);
    if (err != ASR_OK) { fprintf(stderr, "load %s failed: %s\n", path, asr_strerror(err)); exit(1); }
    t0 = now_seconds();
    err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, NULL, &result);
    t1 = now_seconds();
    if (err != ASR_OK) { fprintf(stderr, "recognize %s failed: %s\n", path, asr_strerror(err)); exit(1); }
    printf("%-34s audio %6.2f s   wall %6.3f s   inference %6.3f s   speed x%5.2f realtime\n",
           path, (double)wav.sample_count / (double)ASR_SAMPLE_RATE, t1 - t0, result.inference_seconds,
           ((double)wav.sample_count / (double)ASR_SAMPLE_RATE) / (t1 - t0 > 1e-9 ? (t1 - t0) : 1e-9));
    printf("%-34s result: %s\n", "", result.text);
    asr_result_free(&result);
    asr_wav_free(&wav);
}

int main(int argc, char **argv) {
    static const char *const defaults[] = { "audio/asr_demo.wav", "audio/weather.wav", "audio/offline.wav" };
    asr_engine_t *engine = NULL;
    int i, rc;
    double avg = 0.0;
    printf("asr %s benchmark — whisper.cpp + ggml-small-q5_1 on CPU (wall-clock, varies by machine)\n", asr_version());
    for (i = 0; i < 5; ++i) {
        double t0 = now_seconds();
        engine = NULL;
        rc = (int)asr_create_ex(NULL, &engine);
        if (rc != ASR_OK || engine == NULL) { fprintf(stderr, "asr_create_ex failed: %d\n", rc); return 1; }
        avg += now_seconds() - t0;
        asr_destroy(engine);
    }
    printf("create engine (load whisper.cpp model) + destroy: %.2f ms average over 5 runs\n", avg * 1000.0 / 5.0);
    rc = (int)asr_create_ex(NULL, &engine);
    if (rc != ASR_OK || engine == NULL) { fprintf(stderr, "asr_create_ex failed: %d\n", rc); return 1; }
    if (argc > 1) {
        for (i = 1; i < argc; ++i) bench_file(engine, argv[i]);
    } else {
        for (i = 0; i < (int)(sizeof(defaults) / sizeof(defaults[0])); ++i) bench_file(engine, defaults[i]);
    }
    asr_destroy(engine);
    return 0;
}
