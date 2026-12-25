/*
 * asr_engine.c — offline speech-to-text engine built on whisper.cpp (MIT).
 *
 * Recognition is performed by the third-party whisper.cpp library. This file only:
 *   - locates and loads a ggml Whisper model,
 *   - validates/copies 16 kHz mono float audio,
 *   - configures whisper_full(), collects the segment text, and
 *   - normalises Simplified Chinese spacing/punctuation.
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "asr.h"

#include "whisper.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Built-in domain prompt: keeps output in Simplified Chinese and hints common voice-input words. */
#define ASR_DEFAULT_PROMPT "以下是普通话的语音输入。语音输入、手写输入、键盘输入、设置、打开应用。"

struct asr_engine {
    struct whisper_context *ctx;
    int threads;
#ifdef _WIN32
    SRWLOCK lock;
#endif
};

static double asr_now_seconds(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static char *asr_strdup(const char *text) {
    size_t n;
    char *copy;
    if (text == NULL) return NULL;
    n = strlen(text) + 1u;
    copy = (char *)malloc(n);
    if (copy != NULL) memcpy(copy, text, n);
    return copy;
}

static void asr_whisper_log_silent(enum ggml_log_level level, const char *text, void *user_data) {
    (void)level; (void)text; (void)user_data;
}

static int asr_default_threads(void) {
#ifdef _WIN32
    SYSTEM_INFO info;
    int n;
    GetSystemInfo(&info);
    n = (int)info.dwNumberOfProcessors;
    if (n > 8) n = 8;
    if (n < 1) n = 1;
    return n;
#else
    return 4;
#endif
}

/* ------------------------------------------------------------------------- */
/* Model lookup                                                              */
/* ------------------------------------------------------------------------- */
#ifdef _WIN32

static wchar_t *asr_utf8_to_wide(const char *s) {
    int n;
    wchar_t *w;
    if (s == NULL) return NULL;
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (w == NULL) return NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); return NULL; }
    return w;
}

/* whisper_init_from_file takes a narrow path; convert our wide path to the ANSI code page. */
static char *asr_wide_to_acp(const wchar_t *w) {
    int n;
    char *s;
    if (w == NULL) return NULL;
    n = WideCharToMultiByte(CP_ACP, 0u, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    s = (char *)malloc((size_t)n);
    if (s == NULL) return NULL;
    if (WideCharToMultiByte(CP_ACP, 0u, w, -1, s, n, NULL, NULL) <= 0) { free(s); return NULL; }
    return s;
}

static int asr_file_exists_w(const wchar_t *path) {
    DWORD attrs;
    if (path == NULL || path[0] == L'\0') return 0;
    attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0u;
}

static wchar_t *asr_wide_join(const wchar_t *dir, const wchar_t *name) {
    size_t dl, nl, sep, total, i;
    wchar_t *out;
    if (dir == NULL || name == NULL) return NULL;
    dl = wcslen(dir); nl = wcslen(name);
    sep = (dl > 0u && dir[dl - 1u] != L'\\' && dir[dl - 1u] != L'/') ? 1u : 0u;
    total = dl + sep + nl + 1u;
    out = (wchar_t *)malloc(total * sizeof(wchar_t));
    if (out == NULL) return NULL;
    for (i = 0u; i < dl; ++i) out[i] = dir[i];
    if (sep != 0u) out[dl] = L'\\';
    for (i = 0u; i < nl; ++i) out[dl + sep + i] = name[i];
    out[dl + sep + nl] = L'\0';
    return out;
}

static wchar_t *asr_get_exe_path(void) {
    size_t cap = 512u;
    for (;;) {
        wchar_t *buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
        DWORD n;
        if (buf == NULL) return NULL;
        n = GetModuleFileNameW(NULL, buf, (DWORD)cap);
        if (n == 0u) { free(buf); return NULL; }
        if ((size_t)n + 1u < cap) return buf;
        free(buf);
        if (cap >= 32768u) return NULL;
        cap *= 2u;
    }
}

static wchar_t *asr_wide_dirname(const wchar_t *path) {
    size_t n, cut;
    wchar_t *out;
    if (path == NULL) return NULL;
    n = wcslen(path);
    cut = n;
    while (cut > 0u && path[cut - 1u] != L'\\' && path[cut - 1u] != L'/') --cut;
    if (cut == 0u) {
        out = (wchar_t *)malloc(2u * sizeof(wchar_t));
        if (out != NULL) { out[0] = L'.'; out[1] = L'\0'; }
        return out;
    }
    out = (wchar_t *)malloc((cut + 1u) * sizeof(wchar_t));
    if (out == NULL) return NULL;
    memcpy(out, path, cut * sizeof(wchar_t));
    out[cut] = L'\0';
    return out;
}

static wchar_t *asr_get_env_w(const wchar_t *name) {
    DWORD needed = GetEnvironmentVariableW(name, NULL, 0u);
    wchar_t *buf;
    if (needed == 0u) return NULL;
    buf = (wchar_t *)malloc((size_t)needed * sizeof(wchar_t));
    if (buf == NULL) return NULL;
    if (GetEnvironmentVariableW(name, buf, needed) == 0u || buf[0] == L'\0') { free(buf); return NULL; }
    return buf;
}

static wchar_t *asr_get_cwd_w(void) {
    size_t cap = 1024u;
    for (;;) {
        wchar_t *buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
        DWORD n;
        if (buf == NULL) return NULL;
        n = GetCurrentDirectoryW((DWORD)cap, buf);
        if (n == 0u) { free(buf); return NULL; }
        if ((size_t)n < cap) return buf;
        free(buf);
        cap = (size_t)n + 1u;
        if (cap > 65536u) return NULL;
    }
}

static wchar_t *asr_try_dir_w(const wchar_t *dir) {
    wchar_t *candidate;
    if (dir == NULL) return NULL;
    candidate = asr_wide_join(dir, L"ggml-small-q5_1.bin");
    if (candidate == NULL) return NULL;
    if (asr_file_exists_w(candidate)) return candidate;
    free(candidate);
    return NULL;
}

/* Returns an ANSI-code-page path to the model (to pass to whisper.cpp), or NULL on failure. */
static char *asr_resolve_model_path(const char *explicit_utf8) {
    wchar_t *found = NULL;
    char *acp;
    if (explicit_utf8 != NULL && explicit_utf8[0] != '\0') {
        wchar_t *w = asr_utf8_to_wide(explicit_utf8);
        if (w == NULL) return NULL;
        if (!asr_file_exists_w(w)) { free(w); return NULL; }
        acp = asr_wide_to_acp(w);
        free(w);
        return acp;
    }
    {
        wchar_t *env_model = asr_get_env_w(L"ASR_WHISPER_MODEL");
        if (env_model != NULL) {
            if (asr_file_exists_w(env_model)) acp = asr_wide_to_acp(env_model);
            else acp = NULL;
            free(env_model);
            return acp;
        }
    }
    {
        wchar_t *exe = asr_get_exe_path();
        wchar_t *exe_dir = exe != NULL ? asr_wide_dirname(exe) : NULL;
        wchar_t *cwd = asr_get_cwd_w();
        wchar_t *default_dir = asr_utf8_to_wide(ASR_DEFAULT_MODEL_DIR);
        if (exe_dir != NULL) {
            wchar_t *sub = asr_wide_join(exe_dir, L"models\\whisper");
            if (sub != NULL) { found = asr_try_dir_w(sub); free(sub); }
            if (found == NULL) {
                static const wchar_t *const rel[] = { L"..\\..\\models\\whisper", L"..\\..\\..\\models\\whisper" };
                size_t i;
                for (i = 0u; i < sizeof(rel) / sizeof(rel[0]) && found == NULL; ++i) {
                    sub = asr_wide_join(exe_dir, rel[i]);
                    if (sub != NULL) { found = asr_try_dir_w(sub); free(sub); }
                }
            }
            if (found == NULL) found = asr_try_dir_w(exe_dir);
        }
        if (found == NULL && cwd != NULL) {
            wchar_t *sub = asr_wide_join(cwd, L"models\\whisper");
            if (sub != NULL) { found = asr_try_dir_w(sub); free(sub); }
            if (found == NULL) found = asr_try_dir_w(cwd);
        }
        if (found == NULL) found = asr_try_dir_w(default_dir);
        free(exe); free(exe_dir); free(cwd); free(default_dir);
    }
    if (found == NULL) return NULL;
    acp = asr_wide_to_acp(found);
    free(found);
    return acp;
}

#else /* !_WIN32 */

static char *asr_resolve_model_path(const char *explicit_utf8) {
    const char *candidates[4];
    const char *env = getenv("ASR_WHISPER_MODEL");
    char fallback[1024];
    size_t i;
    if (explicit_utf8 != NULL && explicit_utf8[0] != '\0') {
        FILE *f = fopen(explicit_utf8, "rb");
        if (f != NULL) { fclose(f); return asr_strdup(explicit_utf8); }
        return NULL;
    }
    if (env != NULL && env[0] != '\0') {
        FILE *f = fopen(env, "rb");
        if (f != NULL) { fclose(f); return asr_strdup(env); }
        return NULL;
    }
    snprintf(fallback, sizeof(fallback), "%s/%s", ASR_DEFAULT_MODEL_DIR, "ggml-small-q5_1.bin");
    candidates[0] = fallback;
    candidates[1] = "models/whisper/ggml-small-q5_1.bin";
    candidates[2] = "ggml-small-q5_1.bin";
    candidates[3] = NULL;
    for (i = 0u; candidates[i] != NULL; ++i) {
        FILE *f = fopen(candidates[i], "rb");
        if (f != NULL) { fclose(f); return asr_strdup(candidates[i]); }
    }
    return NULL;
}

#endif

/* ------------------------------------------------------------------------- */
/* Lifecycle                                                                 */
/* ------------------------------------------------------------------------- */

asr_engine_t *asr_create(void) {
    asr_engine_t *engine = NULL;
    if (asr_create_ex(NULL, &engine) != ASR_OK) return NULL;
    return engine;
}

asr_error_t asr_create_ex(const asr_config_t *config, asr_engine_t **out_engine) {
    asr_engine_t *engine;
    char *model_path;
    int threads = 0;
    struct whisper_context_params cparams;
    if (out_engine == NULL) return ASR_ERR_INVALID_ARGUMENT;
    *out_engine = NULL;
    if (config != NULL) {
        if (config->struct_size != 0u && config->struct_size != (uint32_t)sizeof(asr_config_t)) return ASR_ERR_INVALID_ARGUMENT;
        if (config->threads < 0) return ASR_ERR_INVALID_ARGUMENT;
        threads = config->threads;
    }
    if (threads == 0) threads = asr_default_threads();
    if (threads > 64) threads = 64;
    model_path = asr_resolve_model_path(config != NULL ? config->model_path : NULL);
    if (model_path == NULL) return ASR_ERR_MODEL;

    whisper_log_set(asr_whisper_log_silent, NULL);
    engine = (asr_engine_t *)calloc(1u, sizeof(*engine));
    if (engine == NULL) { free(model_path); return ASR_ERR_NO_MEMORY; }
    cparams = whisper_context_default_params();
    cparams.use_gpu = false;
    engine->ctx = whisper_init_from_file_with_params(model_path, cparams);
    free(model_path);
    if (engine->ctx == NULL) { free(engine); return ASR_ERR_MODEL; }
    engine->threads = threads;
#ifdef _WIN32
    InitializeSRWLock(&engine->lock);
#endif
    *out_engine = engine;
    return ASR_OK;
}

void asr_destroy(asr_engine_t *engine) {
    if (engine == NULL) return;
    if (engine->ctx != NULL) whisper_free(engine->ctx);
    free(engine);
}

/* ------------------------------------------------------------------------- */
/* Text normalisation                                                        */
/* ------------------------------------------------------------------------- */

static int asr_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/*
 * Normalise model text:
 *   - trim and collapse whitespace;
 *   - for Chinese output remove spaces touching multibyte (CJK/fullwidth) characters;
 *   - for Chinese output map ASCII , ! ? ; : to fullwidth punctuation.
 * Returns a newly allocated UTF-8 string.
 */
static char *asr_normalize_text(const char *raw, int chinese) {
    size_t len = strlen(raw);
    char *out = (char *)malloc(len * 3u + 2u);
    size_t o = 0u;
    const unsigned char *p = (const unsigned char *)raw;
    int last_ascii = 1;
    if (out == NULL) return NULL;
    while (*p != 0u) {
        if (asr_is_space(*p)) {
            const unsigned char *q = p;
            while (*q != 0u && asr_is_space(*q)) ++q;
            if (*q == 0u) break;
            if (!chinese || (last_ascii && *q < 0x80u)) {
                out[o++] = ' ';
                last_ascii = 1;
            }
            p = q;
            continue;
        }
        if (chinese) {
            const char *replacement = NULL;
            switch (*p) {
            case ',': replacement = "，"; break;
            case '!': replacement = "！"; break;
            case '?': replacement = "？"; break;
            case ';': replacement = "；"; break;
            case ':': replacement = "："; break;
            default: break;
            }
            if (replacement != NULL) {
                size_t rl = strlen(replacement);
                memcpy(out + o, replacement, rl);
                o += rl;
                ++p;
                last_ascii = 0;
                continue;
            }
        }
        {
            unsigned char c = *p;
            size_t clen = c < 0x80u ? 1u : (c < 0xE0u ? 2u : (c < 0xF0u ? 3u : 4u));
            size_t k;
            if (clen > 4u) clen = 1u;
            for (k = 0u; k < clen; ++k) {
                if (p[k] == 0u) { clen = k; break; }
            }
            if (clen == 0u) break;
            memcpy(out + o, p, clen);
            o += clen;
            p += clen;
            last_ascii = (c < 0x80u) ? 1 : 0;
        }
    }
    /* Trim a trailing ASCII space if any. */
    while (o > 0u && out[o - 1u] == ' ') --o;
    out[o] = '\0';
    return out;
}

/* ------------------------------------------------------------------------- */
/* Recognition                                                               */
/* ------------------------------------------------------------------------- */

asr_error_t asr_recognize_pcm(asr_engine_t *engine, const float *samples, size_t sample_count,
                              const asr_options_t *options, asr_result_t *out) {
    float *work = NULL;
    const char *language = NULL;
    const char *prompt;
    int beam_size = 0;
    int translate = 0;
    int multi_segment = 0;
    int auto_language = 0;
    double peak = 0.0, sum_sq = 0.0, rms;
    double t0, t1;
    struct whisper_full_params params;
    int rc, n_segments, language_id, zh_id;
    char *raw = NULL;
    char *normalized = NULL;
    size_t i, total_len = 0u, at = 0u;
    asr_error_t err = ASR_OK;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
        out->language_id = -1;
    }
    if (engine == NULL || out == NULL || samples == NULL) return ASR_ERR_INVALID_ARGUMENT;
    if (sample_count == 0u || sample_count < (size_t)ASR_MIN_SAMPLES) return ASR_ERR_NO_AUDIO;
    if (sample_count > (size_t)INT_MAX) return ASR_ERR_INVALID_ARGUMENT;
    if (options != NULL) {
        if (options->struct_size != 0u && options->struct_size != (uint32_t)sizeof(asr_options_t)) return ASR_ERR_INVALID_ARGUMENT;
        if (options->beam_size < 0 || options->beam_size > 8) return ASR_ERR_INVALID_ARGUMENT;
        beam_size = options->beam_size;
        translate = options->translate != 0;
        multi_segment = options->multi_segment != 0;
        language = options->language;
        prompt = options->initial_prompt;
    } else {
        prompt = NULL;
    }
    if (language == NULL || language[0] == '\0') language = "zh";
    if (strcmp(language, "auto") == 0) { auto_language = 1; language = NULL; }
    if (prompt == NULL) prompt = ASR_DEFAULT_PROMPT;
    else if (prompt[0] == '\0') prompt = NULL;

    work = (float *)malloc(sample_count * sizeof(float));
    if (work == NULL) return ASR_ERR_NO_MEMORY;
    for (i = 0u; i < sample_count; ++i) {
        float v = samples[i];
        if (!isfinite(v)) { err = ASR_ERR_INVALID_AUDIO; goto done; }
        if (v > 1.0f) v = 1.0f;
        else if (v < -1.0f) v = -1.0f;
        work[i] = v;
        {
            double a = (double)v;
            double absv = a < 0.0 ? -a : a;
            if (absv > peak) peak = absv;
            sum_sq += a * a;
        }
    }
    rms = sqrt(sum_sq / (double)sample_count);

    out->audio_seconds = (double)sample_count / (double)ASR_SAMPLE_RATE;
    if (peak < 0.0008 || rms < 0.0003) {
        /* Near-silence: return empty text without running the model (prevents hallucinated phrases). */
        normalized = asr_strdup("");
        if (normalized == NULL) { err = ASR_ERR_NO_MEMORY; goto done; }
        out->text = normalized;
        normalized = NULL; /* ownership transferred to out->text */
        out->segment_count = 0u;
        out->language_id = -1;
        out->inference_seconds = 0.0;
        err = ASR_OK;
        goto done;
    }

#ifdef _WIN32
    AcquireSRWLockExclusive(&engine->lock);
#endif
    params = whisper_full_default_params(beam_size > 0 ? WHISPER_SAMPLING_BEAM_SEARCH : WHISPER_SAMPLING_GREEDY);
    params.n_threads = engine->threads;
    params.translate = translate ? true : false;
    /* v1.9.6: language == NULL triggers auto-detection and then continues transcribing;
     * detect_language = true would stop after detection with an empty result, so keep it false. */
    params.language = auto_language ? NULL : language;
    params.detect_language = false;
    params.initial_prompt = prompt;
    params.no_context = true;
    params.print_realtime = false;
    params.print_progress = false;
    params.print_special = false;
    params.print_timestamps = false;
    params.no_timestamps = true;
    params.single_segment = multi_segment ? false : true;
    params.temperature = 0.0f;
    if (beam_size > 0) params.beam_search.beam_size = beam_size;
    else params.greedy.best_of = 1;

    t0 = asr_now_seconds();
    rc = whisper_full(engine->ctx, params, work, (int)sample_count);
    t1 = asr_now_seconds();
    if (rc != 0) {
#ifdef _WIN32
        ReleaseSRWLockExclusive(&engine->lock);
#endif
        err = ASR_ERR_TRANSCRIBE;
        goto done;
    }
    n_segments = whisper_full_n_segments(engine->ctx);
    language_id = whisper_full_lang_id(engine->ctx);
    if (n_segments < 0) {
#ifdef _WIN32
        ReleaseSRWLockExclusive(&engine->lock);
#endif
        err = ASR_ERR_TRANSCRIBE;
        goto done;
    }
    for (i = 0u; i < (size_t)n_segments; ++i) {
        const char *seg = whisper_full_get_segment_text(engine->ctx, (int)i);
        if (seg != NULL) total_len += strlen(seg);
    }
    raw = (char *)malloc(total_len + 1u);
    if (raw == NULL) {
#ifdef _WIN32
        ReleaseSRWLockExclusive(&engine->lock);
#endif
        err = ASR_ERR_NO_MEMORY;
        goto done;
    }
    for (i = 0u; i < (size_t)n_segments; ++i) {
        const char *seg = whisper_full_get_segment_text(engine->ctx, (int)i);
        size_t sl;
        if (seg == NULL) continue;
        sl = strlen(seg);
        memcpy(raw + at, seg, sl);
        at += sl;
    }
    raw[at] = '\0';
#ifdef _WIN32
    ReleaseSRWLockExclusive(&engine->lock);
#endif
    zh_id = whisper_lang_id("zh");
    normalized = asr_normalize_text(raw, zh_id >= 0 && language_id == zh_id);
    if (normalized == NULL) { err = ASR_ERR_NO_MEMORY; goto done; }

    out->text = normalized;
    normalized = NULL;
    out->segment_count = (size_t)n_segments;
    out->language_id = language_id;
    out->inference_seconds = t1 - t0;
    err = ASR_OK;

done:
    free(raw);
    free(normalized);
    free(work);
    return err;
}
