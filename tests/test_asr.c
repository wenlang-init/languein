#include "asr.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(condition) do { ++g_checks; if (!(condition)) { fprintf(stderr, "  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #condition); ++g_failures; } } while (0)
#define CHECK_INT(actual, expected) do { long long a_ = (long long)(actual), e_ = (long long)(expected); ++g_checks; if (a_ != e_) { fprintf(stderr, "  [FAIL] %s:%d: %s = %lld, expected %lld\n", __FILE__, __LINE__, #actual, a_, e_); ++g_failures; } } while (0)
#define CHECK_STR(actual, expected) do { const char *a_ = (actual), *e_ = (expected); ++g_checks; if (a_ == NULL || strcmp(a_, e_) != 0) { fprintf(stderr, "  [FAIL] %s:%d: %s = \"%s\", expected \"%s\"\n", __FILE__, __LINE__, #actual, a_ == NULL ? "(null)" : a_, e_); ++g_failures; } } while (0)
#define CHECK_NEAR(actual, expected, tolerance) do { double a_ = (double)(actual), e_ = (double)(expected), t_ = (double)(tolerance); ++g_checks; if (!(fabs(a_ - e_) <= t_)) { fprintf(stderr, "  [FAIL] %s:%d: %s = %.6f, expected %.6f +/- %.6f\n", __FILE__, __LINE__, #actual, a_, e_, t_); ++g_failures; } } while (0)

static asr_engine_t *make_engine(void) {
    asr_engine_t *engine = NULL;
    asr_error_t err = asr_create_ex(NULL, &engine);
    if (err != ASR_OK || engine == NULL) {
        fprintf(stderr, "  [FAIL] asr_create_ex returned %d (%s)\n", (int)err, asr_strerror(err));
        ++g_failures;
        return NULL;
    }
    return engine;
}

static void append_u16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v & 0xFFu); p[1] = (unsigned char)((v >> 8) & 0xFFu); }
static void append_u32(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v & 0xFFu); p[1] = (unsigned char)((v >> 8) & 0xFFu); p[2] = (unsigned char)((v >> 16) & 0xFFu); p[3] = (unsigned char)((v >> 24) & 0xFFu); }

/* Build a minimal RIFF/WAVE PCM16 file in buf. Returns total byte size. */
static size_t build_wav(unsigned char *buf, unsigned rate, unsigned channels, const short *interleaved, size_t frames) {
    size_t data_bytes = frames * (size_t)channels * 2u;
    size_t total = 44u + data_bytes;
    memcpy(buf, "RIFF", 4u); append_u32(buf + 4u, (unsigned)(total - 8u)); memcpy(buf + 8u, "WAVE", 4u);
    memcpy(buf + 12u, "fmt ", 4u); append_u32(buf + 16u, 16u);
    append_u16(buf + 20u, 1u); append_u16(buf + 22u, channels); append_u32(buf + 24u, rate);
    append_u32(buf + 28u, rate * channels * 2u); append_u16(buf + 32u, (unsigned short)(channels * 2u)); append_u16(buf + 34u, 16u);
    memcpy(buf + 36u, "data", 4u); append_u32(buf + 40u, (unsigned)data_bytes);
    memcpy(buf + 44u, interleaved, data_bytes);
    return total;
}

static void test_version_and_options(void) {
    asr_config_t config;
    asr_options_t options;
    asr_engine_t *engine = (asr_engine_t *)(uintptr_t)1;
    asr_config_t bad;
    CHECK_STR(asr_version(), "1.0.0");
    CHECK_STR(asr_version(), ASR_VERSION_STRING);
    CHECK(strlen(asr_strerror(ASR_ERR_MODEL)) > 0u);
    CHECK(strlen(asr_strerror(ASR_ERR_TRANSCRIBE)) > 0u);
    CHECK(strcmp(asr_strerror(ASR_ERR_MODEL), asr_strerror(ASR_ERR_IO)) != 0);
    CHECK(strlen(asr_strerror((asr_error_t)-999)) > 0u);
    asr_config_init(&config);
    CHECK_INT(config.struct_size, sizeof(config));
    CHECK(config.model_path == NULL);
    CHECK_INT(config.threads, 0);
    asr_config_init(NULL);
    asr_options_init(&options);
    CHECK_INT(options.struct_size, sizeof(options));
    CHECK(options.language == NULL && options.initial_prompt == NULL);
    CHECK_INT(options.beam_size, 0);
    CHECK_INT(options.translate, 0);
    CHECK_INT(options.multi_segment, 0);
    asr_options_init(NULL);

    CHECK_INT(asr_create_ex(NULL, NULL), ASR_ERR_INVALID_ARGUMENT);
    CHECK_INT(asr_create_ex(&config, &engine), ASR_OK);
    CHECK(engine != NULL);
    asr_destroy(engine);
    engine = NULL;

    asr_config_init(&bad);
    bad.struct_size = 3u;
    engine = (asr_engine_t *)(uintptr_t)1;
    CHECK_INT(asr_create_ex(&bad, &engine), ASR_ERR_INVALID_ARGUMENT);
    CHECK(engine == NULL);
    asr_config_init(&bad);
    bad.threads = -1;
    CHECK_INT(asr_create_ex(&bad, &engine), ASR_ERR_INVALID_ARGUMENT);
    CHECK(engine == NULL);
    asr_config_init(&bad);
    bad.model_path = "Z:/asr-no-such-dir/no-such-model.bin";
    CHECK_INT(asr_create_ex(&bad, &engine), ASR_ERR_MODEL);
    CHECK(engine == NULL);

    asr_config_init(&bad);
    bad.threads = 2;
    CHECK_INT(asr_create_ex(&bad, &engine), ASR_OK);
    CHECK(engine != NULL);
    asr_destroy(engine);
    engine = asr_create();
    CHECK(engine != NULL);
    asr_destroy(engine);
    asr_destroy(NULL);
}

static void test_wav_decoding(void) {
    unsigned char wav[60000];
    short pcm[24000];
    asr_wav_t out;
    size_t i, n;
    asr_error_t err;

    CHECK_INT(asr_wav_load_memory(NULL, 0u, &out), ASR_ERR_INVALID_AUDIO);
    CHECK(out.samples == NULL && out.sample_count == 0u);
    CHECK_INT(asr_wav_load_memory(wav, 10u, NULL), ASR_ERR_INVALID_ARGUMENT);
    memset(wav, 0, sizeof(wav));
    CHECK_INT(asr_wav_load_memory(wav, sizeof(wav), &out), ASR_ERR_INVALID_AUDIO);

    /* 16 kHz mono: values are copied exactly (PCM16 / 32768). */
    for (i = 0u; i < 8000u; ++i) pcm[i] = (short)((int)(i % 2000u) * 12 - 12000);
    n = build_wav(wav, 16000u, 1u, pcm, 8000u);
    CHECK_INT(asr_wav_load_memory(wav, n, &out), ASR_OK);
    CHECK_INT(out.sample_count, 8000);
    CHECK_INT(out.source_sample_rate, 16000);
    CHECK_INT(out.source_channels, 1);
    CHECK_NEAR(out.samples[0], -12000.0 / 32768.0, 1e-6);
    CHECK_NEAR(out.samples[1234], (double)pcm[1234] / 32768.0, 1e-6);
    asr_wav_free(&out);
    CHECK(out.samples == NULL && out.sample_count == 0u);
    asr_wav_free(NULL);

    /* 48 kHz stereo constant (L=16384, R=0) -> mono 0.25, resampled to 16000 samples/s. */
    for (i = 0u; i < 4800u; ++i) { pcm[i * 2u] = 16384; pcm[i * 2u + 1u] = 0; }
    n = build_wav(wav, 48000u, 2u, pcm, 4800u);
    CHECK(n == 44u + 4800u * 4u);
    CHECK_INT(asr_wav_load_memory(wav, n, &out), ASR_OK);
    CHECK_INT(out.sample_count, 1600);
    CHECK_INT(out.source_sample_rate, 48000);
    CHECK_INT(out.source_channels, 2);
    CHECK_NEAR(out.samples[0], 0.25, 1e-6);
    CHECK_NEAR(out.samples[1599], 0.25, 1e-6);
    asr_wav_free(&out);

    /* 8 kHz mono -> 16 kHz upsample. */
    for (i = 0u; i < 800u; ++i) pcm[i] = 8192;
    n = build_wav(wav, 8000u, 1u, pcm, 800u);
    CHECK_INT(asr_wav_load_memory(wav, n, &out), ASR_OK);
    CHECK_INT(out.sample_count, 1600);
    CHECK_INT(out.source_sample_rate, 8000);
    CHECK_NEAR(out.samples[0], 0.25, 1e-6);
    CHECK_NEAR(out.samples[1599], 0.25, 1e-6);
    asr_wav_free(&out);

    /* 22050 Hz mono, 1 second -> 16000 samples. */
    for (i = 0u; i < 22050u; ++i) pcm[i] = 4096;
    n = build_wav(wav, 22050u, 1u, pcm, 22050u);
    CHECK_INT(asr_wav_load_memory(wav, n, &out), ASR_OK);
    CHECK_INT(out.sample_count, 16000);
    CHECK_INT(out.source_sample_rate, 22050);
    asr_wav_free(&out);

    /* Zero frames -> NO_AUDIO. */
    n = build_wav(wav, 16000u, 1u, pcm, 0u);
    CHECK_INT(asr_wav_load_memory(wav, n, &out), ASR_ERR_NO_AUDIO);
    CHECK(out.samples == NULL);

    /* 8-bit PCM -> unsupported. */
    n = build_wav(wav, 16000u, 1u, pcm, 100u);
    append_u16(wav + 34u, 8u);
    CHECK_INT(asr_wav_load_memory(wav, n, &out), ASR_ERR_INVALID_AUDIO);

    /* Truncated data chunk. */
    n = build_wav(wav, 16000u, 1u, pcm, 100u);
    CHECK_INT(asr_wav_load_memory(wav, n - 5u, &out), ASR_ERR_INVALID_AUDIO);
    /* Missing data chunk. */
    memcpy(wav + 36u, "junk", 4u);
    CHECK_INT(asr_wav_load_memory(wav, n, &out), ASR_ERR_INVALID_AUDIO);
    /* Not RIFF. */
    err = asr_wav_load_memory("not a wave file", 16u, &out);
    CHECK_INT(err, ASR_ERR_INVALID_AUDIO);
}

static void test_wav_files(void) {
    asr_wav_t wav;
    asr_error_t err;
    size_t i;
    double peak = 0.0;
    CHECK_INT(asr_wav_load_file(NULL, &wav), ASR_ERR_INVALID_ARGUMENT);
    CHECK_INT(asr_wav_load_file("", &wav), ASR_ERR_INVALID_ARGUMENT);
    CHECK_INT(asr_wav_load_file("audio/asr_demo.wav", NULL), ASR_ERR_INVALID_ARGUMENT);
    err = asr_wav_load_file("Z:/asr-no-such-dir/no-such.wav", &wav);
    CHECK_INT(err, ASR_ERR_IO);
    CHECK(wav.samples == NULL && wav.sample_count == 0u);
    CHECK_INT(asr_wav_load_file("audio/asr_demo.wav", &wav), ASR_OK);
    CHECK_INT(wav.source_sample_rate, 16000);
    CHECK_INT(wav.source_channels, 1);
    CHECK_NEAR((double)wav.sample_count / 16000.0, 3.45, 0.1);
    CHECK(wav.samples != NULL);
    for (i = 0u; i < wav.sample_count; ++i) { double a = fabs((double)wav.samples[i]); if (a > peak) peak = a; }
    CHECK(peak > 0.01 && peak <= 1.0);
    asr_wav_free(&wav);
    CHECK(wav.samples == NULL);
}

static void test_recognition(void) {
    asr_engine_t *engine = make_engine();
    struct ClipCase { const char *file; const char *text; } clips[] = {
        { "audio/asr_demo.wav", "你好，欢迎使用语音输入。" },
        { "audio/weather.wav", "今天天气很好。" },
        { "audio/offline.wav", "手写输入和语音输入都是离线的。" }
    };
    size_t i;
    if (engine == NULL) return;
    for (i = 0u; i < sizeof(clips) / sizeof(clips[0]); ++i) {
        asr_wav_t wav;
        asr_result_t result;
        asr_error_t err;
        CHECK_INT(asr_wav_load_file(clips[i].file, &wav), ASR_OK);
        err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, NULL, &result);
        CHECK_INT(err, ASR_OK);
        CHECK(result.text != NULL);
        CHECK_STR(result.text, clips[i].text);
        CHECK(result.segment_count >= 1u);
        CHECK_INT(result.language_id, 1);
        CHECK_NEAR(result.audio_seconds, (double)wav.sample_count / 16000.0, 1e-9);
        CHECK(result.inference_seconds > 0.0);
        asr_result_free(&result);
        CHECK(result.text == NULL && result.segment_count == 0u && result.language_id == -1);
        asr_result_free(&result);
        asr_wav_free(&wav);
    }
    asr_result_free(NULL);
    asr_destroy(engine);
}

static void test_options_and_validation(void) {
    asr_engine_t *engine = make_engine();
    asr_wav_t wav;
    asr_options_t options;
    asr_result_t result;
    asr_error_t err;
    float shortbuf[100];
    float silence[8000];
    float badbuf[1600];
    size_t i;
    if (engine == NULL) return;
    memset(shortbuf, 0, sizeof(shortbuf));
    memset(silence, 0, sizeof(silence));
    for (i = 0u; i < 1600u; ++i) badbuf[i] = 0.1f;
    badbuf[1234] = (float)NAN;
    CHECK_INT(asr_recognize_pcm(NULL, badbuf, 1600u, NULL, &result), ASR_ERR_INVALID_ARGUMENT);
    CHECK(result.text == NULL && result.language_id == -1);
    CHECK_INT(asr_recognize_pcm(engine, badbuf, 1600u, NULL, NULL), ASR_ERR_INVALID_ARGUMENT);
    CHECK_INT(asr_recognize_pcm(engine, NULL, 1600u, NULL, &result), ASR_ERR_INVALID_ARGUMENT);
    CHECK_INT(asr_recognize_pcm(engine, shortbuf, 0u, NULL, &result), ASR_ERR_NO_AUDIO);
    CHECK_INT(asr_recognize_pcm(engine, shortbuf, 100u, NULL, &result), ASR_ERR_NO_AUDIO);
    CHECK_INT(asr_recognize_pcm(engine, shortbuf, (size_t)INT_MAX + 1u, NULL, &result), ASR_ERR_INVALID_ARGUMENT);
    CHECK_INT(asr_recognize_pcm(engine, badbuf, 1600u, NULL, &result), ASR_ERR_INVALID_AUDIO);
    badbuf[1234] = (float)INFINITY;
    CHECK_INT(asr_recognize_pcm(engine, badbuf, 1600u, NULL, &result), ASR_ERR_INVALID_AUDIO);

    /* Near-silence returns empty text directly (no hallucination, no model run). */
    CHECK_INT(asr_recognize_pcm(engine, silence, 8000u, NULL, &result), ASR_OK);
    CHECK(result.text != NULL && result.text[0] == '\0');
    CHECK_INT(result.segment_count, 0);
    CHECK_INT(result.language_id, -1);
    CHECK_NEAR(result.audio_seconds, 0.5, 1e-9);
    CHECK_NEAR(result.inference_seconds, 0.0, 1e-12);
    asr_result_free(&result);
    CHECK_INT(asr_recognize_pcm(engine, silence, 1599u, NULL, &result), ASR_ERR_NO_AUDIO);

    CHECK_INT(asr_wav_load_file("audio/weather.wav", &wav), ASR_OK);
    asr_options_init(&options);
    options.struct_size = 3u;
    CHECK_INT(asr_recognize_pcm(engine, wav.samples, wav.sample_count, &options, &result), ASR_ERR_INVALID_ARGUMENT);
    asr_options_init(&options);
    options.beam_size = -1;
    CHECK_INT(asr_recognize_pcm(engine, wav.samples, wav.sample_count, &options, &result), ASR_ERR_INVALID_ARGUMENT);
    asr_options_init(&options);
    options.beam_size = 9;
    CHECK_INT(asr_recognize_pcm(engine, wav.samples, wav.sample_count, &options, &result), ASR_ERR_INVALID_ARGUMENT);

    /* Zero-initialised options behave as defaults. */
    memset(&options, 0, sizeof(options));
    CHECK_INT(asr_recognize_pcm(engine, wav.samples, wav.sample_count, &options, &result), ASR_OK);
    CHECK_STR(result.text, "今天天气很好。");
    asr_result_free(&result);

    /* Beam search (width 2) still transcribes the same clip correctly. */
    asr_options_init(&options);
    options.beam_size = 2;
    err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, &options, &result);
    CHECK_INT(err, ASR_OK);
    if (err == ASR_OK) {
        CHECK(result.text != NULL && strstr(result.text, "今天天气很好") != NULL);
        asr_result_free(&result);
    }
    /* Explicit language + empty prompt disables the built-in prompt and is accepted. Without the prompt the
     * model may choose Traditional characters (e.g. 天氣), so only require a non-empty transcription here. */
    asr_options_init(&options);
    options.language = "zh";
    options.initial_prompt = "";
    err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, &options, &result);
    CHECK_INT(err, ASR_OK);
    if (err == ASR_OK) {
        CHECK(result.text != NULL && result.text[0] != '\0');
        asr_result_free(&result);
    }
    asr_wav_free(&wav);
    asr_destroy(engine);
}

#ifdef _WIN32
typedef struct ThreadArg {
    asr_engine_t *engine;
    const float *samples;
    size_t count;
    const char *expected;
    asr_error_t err;
    int ok;
    char text[256];
} ThreadArg;

static DWORD WINAPI recognize_thread(LPVOID param) {
    ThreadArg *arg = (ThreadArg *)param;
    asr_result_t result;
    arg->err = asr_recognize_pcm(arg->engine, arg->samples, arg->count, NULL, &result);
    if (arg->err == ASR_OK && result.text != NULL) {
        snprintf(arg->text, sizeof(arg->text), "%s", result.text);
        arg->ok = strcmp(arg->text, arg->expected) == 0;
        asr_result_free(&result);
    }
    return 0;
}

static void test_concurrent_recognition(void) {
    asr_engine_t *engine = make_engine();
    asr_wav_t a, b;
    ThreadArg ta, tb;
    HANDLE threads[2];
    if (engine == NULL) return;
    CHECK_INT(asr_wav_load_file("audio/asr_demo.wav", &a), ASR_OK);
    CHECK_INT(asr_wav_load_file("audio/weather.wav", &b), ASR_OK);
    memset(&ta, 0, sizeof(ta)); memset(&tb, 0, sizeof(tb));
    ta.engine = tb.engine = engine;
    ta.samples = a.samples; ta.count = a.sample_count; ta.expected = "你好，欢迎使用语音输入。";
    tb.samples = b.samples; tb.count = b.sample_count; tb.expected = "今天天气很好。";
    threads[0] = CreateThread(NULL, 0u, recognize_thread, &ta, 0u, NULL);
    threads[1] = CreateThread(NULL, 0u, recognize_thread, &tb, 0u, NULL);
    CHECK(threads[0] != NULL && threads[1] != NULL);
    if (threads[0] != NULL && threads[1] != NULL) {
        WaitForMultipleObjects(2u, threads, TRUE, 60000u);
        CHECK_INT(ta.err, ASR_OK);
        CHECK_INT(tb.err, ASR_OK);
        CHECK_STR(ta.text, ta.expected);
        CHECK_STR(tb.text, tb.expected);
        CHECK(ta.ok && tb.ok);
    }
    if (threads[0] != NULL) CloseHandle(threads[0]);
    if (threads[1] != NULL) CloseHandle(threads[1]);
    asr_wav_free(&a);
    asr_wav_free(&b);
    asr_destroy(engine);
}
#endif

static void test_audio_assets(void) {
    static const char *const files[] = { "audio/asr_demo.wav", "audio/weather.wav", "audio/china.wav", "audio/settings.wav", "audio/offline.wav", "audio/meeting.wav" };
    size_t i;
    for (i = 0u; i < sizeof(files) / sizeof(files[0]); ++i) {
        asr_wav_t wav;
        CHECK_INT(asr_wav_load_file(files[i], &wav), ASR_OK);
        CHECK(wav.sample_count > 16000u);
        CHECK_INT(wav.source_sample_rate, 16000);
        CHECK_INT(wav.source_channels, 1);
        asr_wav_free(&wav);
    }
}

static void run_test(const char *name, void (*fn)(void)) {
    int before_failures = g_failures, before_checks = g_checks;
    fn();
    printf("%-42s %s (%d checks)\n", name, g_failures == before_failures ? "PASS" : "FAIL", g_checks - before_checks);
    fflush(stdout);
}

int main(void) {
    printf("asr %s — UCRT64 C11 unit tests (whisper.cpp + ggml-small-q5_1 backend)\n", asr_version());
    run_test("version_and_options", test_version_and_options);
    run_test("wav_decoding", test_wav_decoding);
    run_test("wav_files_and_assets", test_wav_files);
    run_test("audio_assets", test_audio_assets);
    run_test("recognition", test_recognition);
    run_test("options_and_validation", test_options_and_validation);
#ifdef _WIN32
    run_test("concurrent_recognition", test_concurrent_recognition);
#endif
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
