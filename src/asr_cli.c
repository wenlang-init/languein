#include "asr.h"
#include "asr_mic.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#ifndef ASR_DEFAULT_AUDIO_DIR
#define ASR_DEFAULT_AUDIO_DIR "audio"
#endif

typedef struct DemoClip {
    const char *file;
    const char *expected;
} DemoClip;

static const DemoClip DEMO_CLIPS[] = {
    { "asr_demo.wav", "你好，欢迎使用语音输入。" },
    { "weather.wav",  "今天天气很好。" },
    { "offline.wav",  "手写输入和语音输入都是离线的。" },
    { "settings.wav", "请打开设置。" }
};

static void cli_enable_utf8(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

static void cli_usage(FILE *stream) {
    fprintf(stream,
            "asr_cli %s — 离线语音输入（语音转文字）命令行演示\n"
            "识别核心：开源 whisper.cpp（MIT）+ ggml-small-q5_1 模型，本地 CPU 推理，无需联网。\n"
            "\n用法：\n"
            "  asr_cli --file <a.wav>       识别 16-bit PCM WAV（单/双声道，自动重采样到 16 kHz）\n"
            "  asr_cli --demo               依次识别内置的 4 段示例语音\n"
            "  asr_cli --mic                从默认麦克风录音，按 Enter 停止并识别\n"
            "\n选项：\n"
            "  --model <path>              指定 whisper.cpp ggml 模型（默认自动查找 ggml-small-q5_1.bin）\n"
            "  --language <zh|auto|en>     语言（默认 zh）\n"
            "  --beam <0-8>                0=贪心（默认）；1-8=束搜索宽度\n"
            "  --translate                 翻译为英文而不是按原语言转写\n"
            "  --multi-segment             允许多片段输出（默认单片段）\n"
            "  --prompt <text>             初始提示词；传空串 \"\" 关闭内置简体中文提示\n"
            "  --threads <n>               CPU 线程数（0=自动，默认）\n"
            "  --version / -h              显示版本 / 本帮助\n"
            "\n运行时文件：models\\whisper\\ggml-small-q5_1.bin（随仓库提供），默认在程序目录、当前目录\n"
            "及源码目录查找；可用环境变量 ASR_WHISPER_MODEL 指定。\n"
            "许可：whisper.cpp（MIT，Copyright (c) 2023-2026 The ggml authors）；Whisper 模型（MIT，\n"
            "Copyright (c) 2022 OpenAI）。声明见 THIRD_PARTY_NOTICES.md 与 third_party/whisper.cpp/。\n",
            asr_version());
}

static int cli_parse_int(const char *text, int lo, int hi, int *out) {
    char *end = NULL;
    long v;
    errno = 0;
    v = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || v < lo || v > hi) return -1;
    *out = (int)v;
    return 0;
}

#ifdef _WIN32
static wchar_t *cli_utf8_to_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (w == NULL) return NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); return NULL; }
    return w;
}

static char *cli_wide_to_utf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0u, w, -1, NULL, 0, NULL, NULL);
    char *s;
    if (n <= 0) return NULL;
    s = (char *)malloc((size_t)n);
    if (s == NULL) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0u, w, -1, s, n, NULL, NULL) <= 0) { free(s); return NULL; }
    return s;
}

static int cli_file_exists(const char *utf8_path) {
    wchar_t *w = cli_utf8_to_wide(utf8_path);
    DWORD attrs;
    if (w == NULL) return 0;
    attrs = GetFileAttributesW(w);
    free(w);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0u;
}

static char *cli_exe_dir_utf8(void) {
    size_t cap = 512u;
    for (;;) {
        wchar_t *buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
        DWORD n;
        size_t cut;
        char *result;
        if (buf == NULL) return NULL;
        n = GetModuleFileNameW(NULL, buf, (DWORD)cap);
        if (n == 0u) { free(buf); return NULL; }
        if ((size_t)n + 1u >= cap) { free(buf); cap *= 2u; continue; }
        cut = (size_t)n;
        while (cut > 0u && buf[cut - 1u] != L'\\' && buf[cut - 1u] != L'/') --cut;
        buf[cut] = L'\0';
        result = cli_wide_to_utf8(buf);
        free(buf);
        return result;
    }
}

static char *cli_join(const char *a, const char *b) {
    size_t la, lb;
    char *out;
    if (a == NULL || b == NULL) return NULL;
    la = strlen(a); lb = strlen(b);
    out = (char *)malloc(la + lb + 2u);
    if (out == NULL) return NULL;
    memcpy(out, a, la);
    if (la > 0u && a[la - 1u] != '/' && a[la - 1u] != '\\') out[la++] = '/';
    memcpy(out + la, b, lb + 1u);
    return out;
}

static char *cli_find_audio(const char *name) {
    char *exe_dir = cli_exe_dir_utf8();
    const char *rel[] = { "audio", "../../audio", "../../../audio" };
    size_t i;
    char *candidate;
    if (exe_dir != NULL) {
        for (i = 0u; i < sizeof(rel) / sizeof(rel[0]); ++i) {
            char *dir = cli_join(exe_dir, rel[i]);
            candidate = cli_join(dir, name);
            free(dir);
            if (candidate != NULL && cli_file_exists(candidate)) { free(exe_dir); return candidate; }
            free(candidate);
        }
    }
    free(exe_dir);
    candidate = cli_join("audio", name);
    if (candidate != NULL && cli_file_exists(candidate)) return candidate;
    free(candidate);
    if (cli_file_exists(name)) return _strdup(name);
    candidate = cli_join(ASR_DEFAULT_AUDIO_DIR, name);
    if (candidate != NULL && cli_file_exists(candidate)) return candidate;
    free(candidate);
    return NULL;
}
#else
static char *cli_join(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b);
    char *out = (char *)malloc(la + lb + 2u);
    if (out == NULL) return NULL;
    memcpy(out, a, la);
    if (la > 0u && a[la - 1u] != '/') out[la++] = '/';
    memcpy(out + la, b, lb + 1u);
    return out;
}
static char *cli_find_audio(const char *name) {
    static const char *const dirs[] = { "audio", "../../audio", "../../../audio", ASR_DEFAULT_AUDIO_DIR };
    size_t i;
    for (i = 0u; i < sizeof(dirs) / sizeof(dirs[0]); ++i) {
        char *candidate = cli_join(dirs[i], name);
        FILE *f;
        if (candidate == NULL) continue;
        f = fopen(candidate, "rb");
        if (f != NULL) { fclose(f); return candidate; }
        free(candidate);
    }
    return NULL;
}
#endif

static const char *cli_language_name(int id) {
    if (id < 0) return "未知";
    if (id == 1) return "zh";
    if (id == 0) return "en";
    return "其他";
}

static void cli_print_result(const asr_result_t *result, const asr_wav_t *wav, const char *label) {
    printf("识别对象：%s\n", label);
    if (wav != NULL) {
        printf("原始音频：%u Hz，%u 声道；识别输入：%.2f s（16 kHz 单声道）\n",
               wav->source_sample_rate, wav->source_channels, result->audio_seconds);
    } else {
        printf("识别输入：%.2f s（16 kHz 单声道）\n", result->audio_seconds);
    }
    if (result->segment_count == 0u) {
        printf("语言：%s\n", result->language_id < 0 ? "未判定（静音或过短）" : cli_language_name(result->language_id));
    } else {
        printf("语言：%s（whisper 语言编号 %d）\n", cli_language_name(result->language_id), result->language_id);
    }
    printf("识别结果：%s\n", (result->text != NULL && result->text[0] != '\0') ? result->text : "（未识别到语音）");
    printf("推理耗时：%.2f s\n", result->inference_seconds);
}

static void cli_apply_options(const asr_options_t *options, asr_config_t *config) {
    (void)options; (void)config;
}

static int cli_run_file(asr_engine_t *engine, const asr_options_t *options, const char *path) {
    asr_wav_t wav;
    asr_result_t result;
    asr_error_t err = asr_wav_load_file(path, &wav);
    if (err != ASR_OK) {
        fprintf(stderr, "无法读取音频文件 %s：%s (%d)\n", path, asr_strerror(err), (int)err);
        return 2;
    }
    err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, options, &result);
    if (err != ASR_OK) {
        fprintf(stderr, "识别失败：%s (%d)\n", asr_strerror(err), (int)err);
        asr_wav_free(&wav);
        return 2;
    }
    cli_print_result(&result, &wav, path);
    asr_result_free(&result);
    asr_wav_free(&wav);
    return 0;
}

static int cli_demo(asr_engine_t *engine, const asr_options_t *options) {
    size_t i, ok = 0u, total = 0u;
    printf("== asr %s 离线语音识别演示（whisper.cpp + ggml-small-q5_1）==\n", asr_version());
    printf("说明：示例音频由 Windows SAPI（Microsoft Huihui，zh-CN）合成，16 kHz 单声道 16-bit PCM。\n\n");
    for (i = 0u; i < sizeof(DEMO_CLIPS) / sizeof(DEMO_CLIPS[0]); ++i) {
        char *path = cli_find_audio(DEMO_CLIPS[i].file);
        asr_wav_t wav;
        asr_result_t result;
        asr_error_t err;
        if (path == NULL) { fprintf(stderr, "[%zu] 缺少示例音频 %s\n", i + 1u, DEMO_CLIPS[i].file); return 2; }
        err = asr_wav_load_file(path, &wav);
        if (err != ASR_OK) { fprintf(stderr, "[%zu] 读取失败 %s：%s\n", i + 1u, path, asr_strerror(err)); free(path); return 2; }
        err = asr_recognize_pcm(engine, wav.samples, wav.sample_count, options, &result);
        if (err != ASR_OK) { fprintf(stderr, "[%zu] 识别失败：%s\n", i + 1u, asr_strerror(err)); asr_wav_free(&wav); free(path); return 2; }
        printf("[%zu] %s\n    参考文本：%s\n    识别结果：%s\n    音频 %.2f s · 推理 %.2f s · 语言 %s · %zu 片段\n\n",
               i + 1u, path, DEMO_CLIPS[i].expected,
               (result.text != NULL && result.text[0] != '\0') ? result.text : "（未识别到语音）",
               result.audio_seconds, result.inference_seconds, cli_language_name(result.language_id), result.segment_count);
        ++total;
        if (result.text != NULL && strcmp(result.text, DEMO_CLIPS[i].expected) == 0) ++ok;
        asr_result_free(&result);
        asr_wav_free(&wav);
        free(path);
    }
    printf("演示结束：%zu 段中 %zu 段与参考文本逐字一致（同音字/数字写法差异见上）。\n", total, ok);
    return 0;
}

static int cli_mic(asr_engine_t *engine, const asr_options_t *options) {
    asr_mic_t *mic = NULL;
    char errbuf[256];
    float *samples = NULL;
    size_t count = 0u;
    asr_result_t result;
    asr_error_t err;
    printf("正在录音（最长 %d 秒）… 说话结束后按 Enter 停止并识别\n", ASR_MIC_DEFAULT_MAX_SECONDS);
    fflush(stdout);
    err = asr_mic_start(&mic, ASR_MIC_DEFAULT_MAX_SECONDS, errbuf, sizeof(errbuf));
    if (err != ASR_OK) {
        fprintf(stderr, "无法开始录音：%s (%d)\n", err != ASR_OK && errbuf[0] != '\0' ? errbuf : asr_strerror(err), (int)err);
        return 2;
    }
    (void)getchar();
    err = asr_mic_stop(mic, &samples, &count);
    if (err != ASR_OK) {
        fprintf(stderr, "停止录音失败：%s (%d)\n", asr_strerror(err), (int)err);
        return 2;
    }
    if (count == 0u) {
        asr_samples_free(samples);
        fprintf(stderr, "没有录到声音：请检查麦克风权限或录音设备后重试\n");
        return 2;
    }
    err = asr_recognize_pcm(engine, samples, count, options, &result);
    asr_samples_free(samples);
    if (err != ASR_OK) {
        fprintf(stderr, "识别失败：%s (%d)\n", asr_strerror(err), (int)err);
        return 2;
    }
    printf("麦克风录音 %.2f s\n", (double)count / (double)ASR_SAMPLE_RATE);
    cli_print_result(&result, NULL, "麦克风输入");
    asr_result_free(&result);
    return 0;
}

int main(int argc, char **argv) {
    const char *file = NULL, *model = NULL, *language = NULL, *prompt = NULL;
    int threads = 0, beam = 0, translate = 0, multi_segment = 0;
    int do_demo = 0, do_mic = 0, i;
    asr_config_t config;
    asr_options_t options;
    asr_engine_t *engine = NULL;
    asr_error_t err;
    int exit_code = 0;

    cli_enable_utf8();
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) { cli_usage(stdout); return 0; }
        else if (strcmp(argv[i], "--version") == 0) { printf("asr %s\n", asr_version()); return 0; }
        else if (strcmp(argv[i], "--demo") == 0) do_demo = 1;
        else if (strcmp(argv[i], "--mic") == 0) do_mic = 1;
        else if (strcmp(argv[i], "--translate") == 0) translate = 1;
        else if (strcmp(argv[i], "--multi-segment") == 0) multi_segment = 1;
        else if (strcmp(argv[i], "--file") == 0) { if (i + 1 >= argc) { fprintf(stderr, "--file 需要一个 WAV 路径\n"); return 2; } file = argv[++i]; }
        else if (strcmp(argv[i], "--model") == 0) { if (i + 1 >= argc) { fprintf(stderr, "--model 需要一个路径\n"); return 2; } model = argv[++i]; }
        else if (strcmp(argv[i], "--language") == 0) { if (i + 1 >= argc) { fprintf(stderr, "--language 需要一个参数\n"); return 2; } language = argv[++i]; }
        else if (strcmp(argv[i], "--prompt") == 0) { if (i + 1 >= argc) { fprintf(stderr, "--prompt 需要一个参数\n"); return 2; } prompt = argv[++i]; }
        else if (strcmp(argv[i], "--beam") == 0) { if (i + 1 >= argc || cli_parse_int(argv[i + 1], 0, 8, &beam) != 0) { fprintf(stderr, "--beam 需要 0-8 的整数\n"); return 2; } ++i; }
        else if (strcmp(argv[i], "--threads") == 0) { if (i + 1 >= argc || cli_parse_int(argv[i + 1], 0, 64, &threads) != 0) { fprintf(stderr, "--threads 需要 0-64 的整数\n"); return 2; } ++i; }
        else { fprintf(stderr, "未知参数：%s\n\n", argv[i]); cli_usage(stderr); return 2; }
    }
    if (!do_demo && !do_mic && file == NULL) { cli_usage(stdout); return 0; }
    if ((do_demo ? 1 : 0) + (do_mic ? 1 : 0) + (file != NULL ? 1 : 0) > 1) {
        fprintf(stderr, "--file、--demo、--mic 只能同时使用一个\n");
        return 2;
    }
    asr_config_init(&config);
    config.model_path = model;
    config.threads = threads;
    asr_options_init(&options);
    options.language = language;
    options.initial_prompt = prompt;
    options.beam_size = beam;
    options.translate = translate;
    options.multi_segment = multi_segment;
    cli_apply_options(&options, &config);

    err = asr_create_ex(&config, &engine);
    if (err != ASR_OK || engine == NULL) {
        fprintf(stderr, "无法创建引擎：%s (%d)\n", asr_strerror(err), (int)err);
        fprintf(stderr, "请检查 whisper.cpp 模型 ggml-small-q5_1.bin 是否位于程序目录 models\\whisper\\ 下。\n");
        return 2;
    }
    if (do_demo) exit_code = cli_demo(engine, &options);
    else if (do_mic) exit_code = cli_mic(engine, &options);
    else {
        printf("== asr %s 离线语音转文字 ==\n", asr_version());
        exit_code = cli_run_file(engine, &options, file);
    }
    asr_destroy(engine);
    return exit_code;
}
