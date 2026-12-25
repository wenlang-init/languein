#include "tts.h"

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

static uint16_t rd16(const unsigned char *p) { return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static void test_version_and_config(void) {
    tts_config_t config;
    tts_engine_t *engine = (tts_engine_t *)(uintptr_t)1;
    tts_config_t bad;
    CHECK_STR(tts_version(), "1.0.0");
    CHECK_STR(tts_version(), TTS_VERSION_STRING);
    CHECK(strlen(tts_strerror(TTS_ERR_NOT_AVAILABLE)) > 0u);
    CHECK(strlen(tts_strerror(TTS_ERR_VOICE_NOT_FOUND)) > 0u);
    CHECK(strcmp(tts_strerror(TTS_ERR_IO), tts_strerror(TTS_ERR_SYNTHESIS)) != 0);
    CHECK(strlen(tts_strerror((tts_error_t)-999)) > 0u);
    tts_config_init(&config);
    CHECK_INT(config.struct_size, sizeof(config));
    CHECK(config.voice_name == NULL);
    CHECK_INT(config.rate, 0);
    CHECK_INT(config.volume, 100);
    tts_config_init(NULL);

    CHECK_INT(tts_create_ex(NULL, NULL), TTS_ERR_INVALID_ARGUMENT);
    tts_config_init(&bad);
    bad.struct_size = 3u;
    CHECK_INT(tts_create_ex(&bad, &engine), TTS_ERR_INVALID_ARGUMENT);
    CHECK(engine == NULL);
    tts_config_init(&bad);
    bad.rate = 11;
    CHECK_INT(tts_create_ex(&bad, &engine), TTS_ERR_INVALID_ARGUMENT);
    CHECK(engine == NULL);
    tts_config_init(&bad);
    bad.rate = -11;
    CHECK_INT(tts_create_ex(&bad, &engine), TTS_ERR_INVALID_ARGUMENT);
    tts_config_init(&bad);
    bad.volume = 101;
    CHECK_INT(tts_create_ex(&bad, &engine), TTS_ERR_INVALID_ARGUMENT);
    tts_config_init(&bad);
    bad.volume = -1;
    CHECK_INT(tts_create_ex(&bad, &engine), TTS_ERR_INVALID_ARGUMENT);
    tts_config_init(&bad);
    CHECK_INT(tts_create_ex(&bad, &engine), TTS_OK);
    CHECK(engine != NULL);
    tts_destroy(engine);
    engine = tts_create();
    CHECK(engine != NULL);
    tts_destroy(engine);
    tts_destroy(NULL);

    /* Unknown voice name -> specific error. */
    tts_config_init(&bad);
    bad.voice_name = "NoSuchVoiceXYZ_42";
    engine = (tts_engine_t *)(uintptr_t)1;
    CHECK_INT(tts_create_ex(&bad, &engine), TTS_ERR_VOICE_NOT_FOUND);
    CHECK(engine == NULL);
}

static void test_voice_and_controls(void) {
    tts_engine_t *engine = NULL;
    tts_config_t config;
    tts_info_t info;
    CHECK_INT(tts_create_ex(NULL, &engine), TTS_OK);
    CHECK(engine != NULL);
    if (engine == NULL) return;
    CHECK_INT(tts_get_info(NULL, &info), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_get_info(engine, NULL), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_get_info(engine, &info), TTS_OK);
    CHECK(info.voice_name[0] != '\0');
    CHECK(strstr(info.voice_name, "Huihui") != NULL || strstr(info.voice_name, "Chinese") != NULL || strstr(info.voice_name, "中文") != NULL);
    CHECK_INT(info.rate, 0);
    CHECK_INT(info.volume, 100);
    CHECK_INT(info.speaking, 0);
    printf("  selected voice: %s\n", info.voice_name);

    CHECK_INT(tts_set_rate(engine, 5), TTS_OK);
    CHECK_INT(tts_set_rate(engine, -10), TTS_OK);
    CHECK_INT(tts_set_rate(engine, 11), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_set_rate(engine, -11), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_set_rate(NULL, 0), TTS_ERR_INVALID_ARGUMENT);
    tts_get_info(engine, &info);
    CHECK_INT(info.rate, -10);
    CHECK_INT(tts_set_rate(engine, 2), TTS_OK);

    CHECK_INT(tts_set_volume(engine, 80), TTS_OK);
    CHECK_INT(tts_set_volume(engine, 0), TTS_OK);
    CHECK_INT(tts_set_volume(engine, 101), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_set_volume(engine, -1), TTS_ERR_INVALID_ARGUMENT);
    tts_get_info(engine, &info);
    CHECK_INT(info.volume, 0);
    CHECK_INT(tts_set_volume(engine, 100), TTS_OK);

    /* Explicit voice selection by substring of the description/id. */
    tts_destroy(engine);
    engine = NULL;
    tts_config_init(&config);
    config.voice_name = "Huihui";
    config.rate = 3;
    config.volume = 70;
    CHECK_INT(tts_create_ex(&config, &engine), TTS_OK);
    CHECK(engine != NULL);
    if (engine != NULL) {
        tts_get_info(engine, &info);
        CHECK(strstr(info.voice_name, "Huihui") != NULL);
        CHECK_INT(info.rate, 3);
        CHECK_INT(info.volume, 70);
        tts_destroy(engine);
    }
}

static void test_arguments(void) {
    tts_engine_t *engine = NULL;
    tts_info_t info;
    if (tts_create_ex(NULL, &engine) != TTS_OK) { ++g_failures; return; }
    CHECK_INT(tts_speak(NULL, "你好", 0u), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_speak(engine, NULL, 0u), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_speak(engine, "", 0u), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_speak(engine, "你好", 0x80000000u), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_speak(engine, "\xFF\xFE", 0u), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_stop(NULL), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_is_speaking(NULL), 0);
    CHECK_INT(tts_save_wav(NULL, "你好", "x.wav"), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_save_wav(engine, "", "x.wav"), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_save_wav(engine, "你好", NULL), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_save_wav(engine, "你好", ""), TTS_ERR_INVALID_ARGUMENT);
    CHECK_INT(tts_save_wav(engine, "你好", "Z:/tts-no-such-dir/no-such-file.wav"), TTS_ERR_IO);
    /* Engine must remain usable after a failed WAV save. */
    CHECK_INT(tts_get_info(engine, &info), TTS_OK);
    CHECK_INT(info.speaking, 0);
    tts_destroy(engine);
}

static void test_save_wav(void) {
    const char *path = "tts_unit_test.wav";
    tts_engine_t *engine = NULL;
    unsigned char *bytes = NULL;
    FILE *fp;
    long size;
    size_t fmt_off = 0u, data_off = 0u, data_size = 0u;
    unsigned format = 0u, channels = 0u, rate = 0u, bits = 0u;
    size_t p;
    double duration;
    int peak = 0;
    if (tts_create_ex(NULL, &engine) != TTS_OK) { ++g_failures; return; }
    remove(path);
    CHECK_INT(tts_save_wav(engine, "你好，欢迎使用语音输入。", path), TTS_OK);
    fp = fopen(path, "rb");
    CHECK(fp != NULL);
    if (fp != NULL) {
        fseek(fp, 0, SEEK_END);
        size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        CHECK(size > 40000);
        bytes = (unsigned char *)malloc((size_t)size);
        CHECK(bytes != NULL && fread(bytes, 1u, (size_t)size, fp) == (size_t)size);
        fclose(fp);
        if (bytes != NULL && size > 44) {
            CHECK(memcmp(bytes, "RIFF", 4u) == 0 && memcmp(bytes + 8u, "WAVE", 4u) == 0);
            p = 12u;
            while (p + 8u <= (size_t)size) {
                uint32_t csize = rd32(bytes + p + 4u);
                if (memcmp(bytes + p, "fmt ", 4u) == 0) {
                    fmt_off = p + 8u;
                    format = rd16(bytes + fmt_off);
                    channels = rd16(bytes + fmt_off + 2u);
                    rate = rd32(bytes + fmt_off + 4u);
                    bits = rd16(bytes + fmt_off + 14u);
                } else if (memcmp(bytes + p, "data", 4u) == 0) {
                    data_off = p + 8u;
                    data_size = csize;
                }
                p += 8u + csize + (csize & 1u);
            }
            CHECK(fmt_off != 0u && data_off != 0u);
            CHECK_INT(format, 1);          /* PCM */
            CHECK_INT(channels, 1);
            CHECK_INT(rate, 16000);
            CHECK_INT(bits, 16);
            CHECK(data_size > 32000u && data_off + data_size <= (size_t)size);
            duration = (double)data_size / 32000.0;
            CHECK(duration > 2.0 && duration < 7.0);
            for (p = 0u; p + 2u <= data_size; p += 2u) {
                int v = (int)(int16_t)rd16(bytes + data_off + p);
                if (v < 0) v = -v;
                if (v > peak) peak = v;
            }
            CHECK(peak > 1000);
            printf("  synthesized WAV: %ld bytes, %.2f s, peak amplitude %d\n", size, duration, peak);
        }
        free(bytes);
    }
    /* Saving again overwrites the same path, and the engine can synthesize another clip. */
    CHECK_INT(tts_save_wav(engine, "今天天气很好。", path), TTS_OK);
    fp = fopen(path, "rb");
    CHECK(fp != NULL);
    if (fp != NULL) {
        fseek(fp, 0, SEEK_END);
        size = ftell(fp);
        fclose(fp);
        CHECK(size > 20000);
    }
    remove(path);
    CHECK(fopen(path, "rb") == NULL);
    tts_destroy(engine);
}

#ifdef _WIN32
static void test_async_speak_and_stop(void) {
    tts_engine_t *engine = NULL;
    int saw_speaking = 0, i;
    if (tts_create_ex(NULL, &engine) != TTS_OK) { ++g_failures; return; }
    /* Mute the output while still exercising the real playback state machine. */
    CHECK_INT(tts_set_volume(engine, 0), TTS_OK);
    CHECK_INT(tts_speak(engine, "你好，欢迎使用语音输入。", TTS_SPEAK_ASYNC), TTS_OK);
    for (i = 0; i < 80 && !saw_speaking; ++i) {
        Sleep(50);
        if (tts_is_speaking(engine)) saw_speaking = 1;
    }
    CHECK(saw_speaking == 1);
    CHECK_INT(tts_stop(engine), TTS_OK);
    for (i = 0; i < 40; ++i) {
        if (!tts_is_speaking(engine)) break;
        Sleep(25);
    }
    CHECK_INT(tts_is_speaking(engine), 0);
    CHECK_INT(tts_stop(engine), TTS_OK);
    CHECK_INT(tts_set_volume(engine, 100), TTS_OK);
    /* Synchronous speech completes without an error (muted to keep tests quiet). */
    CHECK_INT(tts_set_volume(engine, 0), TTS_OK);
    CHECK_INT(tts_speak(engine, "你好。", TTS_SPEAK_SYNC), TTS_OK);
    CHECK_INT(tts_is_speaking(engine), 0);
    tts_destroy(engine);
}
#endif

static void run_test(const char *name, void (*fn)(void)) {
    int before_failures = g_failures, before_checks = g_checks;
    fn();
    printf("%-42s %s (%d checks)\n", name, g_failures == before_failures ? "PASS" : "FAIL", g_checks - before_checks);
    fflush(stdout);
}

int main(void) {
    printf("tts %s — Windows SAPI 5 text-to-speech unit tests\n", tts_version());
    run_test("version_and_config", test_version_and_config);
    run_test("voice_and_controls", test_voice_and_controls);
    run_test("arguments_and_errors", test_arguments);
    run_test("save_wav", test_save_wav);
#ifdef _WIN32
    run_test("async_speak_and_stop", test_async_speak_and_stop);
#endif
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
