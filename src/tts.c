/* tts.c — text-to-speech output built on the Windows SAPI 5 COM voice (ISpVoice). */
#ifdef _WIN32
#define COBJMACROS
#define INITGUID
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <sapi.h>
#include <wchar.h>
#include <wctype.h>
#endif

#include "tts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

/* SPDFID_WaveFormatEx is defined in the Windows SDK import library, not in sapi.h; instantiate it here. */
static const GUID TTS_WAVEFORMAT_GUID = { 0xc31adbaeu, 0x527fu, 0x4ff5u, { 0xa2, 0x30, 0xf6, 0x2b, 0xb6, 0x1f, 0xf7, 0x0c } };

struct tts_engine {
    ISpVoice *voice;
    int com_initialized;
    int rate;
    int volume;
    char voice_name[160];
};

static wchar_t *tts_utf8_to_wide(const char *s) {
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

static void tts_wide_to_utf8(const wchar_t *w, char *dst, size_t cap) {
    int n;
    if (cap == 0u) return;
    if (w == NULL) { dst[0] = '\0'; return; }
    n = WideCharToMultiByte(CP_UTF8, 0u, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0 || (size_t)n > cap) {
        /* Convert as much as fits. */
        if (n > 1) {
            int fit = (int)(cap - 1u);
            int used = WideCharToMultiByte(CP_UTF8, 0u, w, -1, dst, fit, NULL, NULL);
            if (used < 0) used = 0;
            dst[used < fit ? used : fit] = '\0';
        } else {
            dst[0] = '\0';
        }
        return;
    }
    WideCharToMultiByte(CP_UTF8, 0u, w, -1, dst, n, NULL, NULL);
    dst[cap - 1u] = '\0';
}

/* Case-insensitive wide substring search (needle is already lowercase or ASCII mixed). */
static int tts_contains_ci_w(const wchar_t *haystack, const wchar_t *needle) {
    size_t nl, i, j;
    if (haystack == NULL || needle == NULL) return 0;
    nl = wcslen(needle);
    if (nl == 0u) return 1;
    for (i = 0u; haystack[i] != L'\0'; ++i) {
        for (j = 0u; j < nl; ++j) {
            wchar_t a = haystack[i + j];
            wchar_t b = needle[j];
            if (a == L'\0') break;
            if (towlower(a) != towlower(b)) break;
        }
        if (j == nl) return 1;
    }
    return 0;
}

/* Token preference: requested substring (description or token id) else first zh-CN voice else first installed voice. */
static tts_error_t tts_choose_voice(ISpVoice *voice, const char *wanted_utf8, char *out_name, size_t out_cap) {
    ISpObjectTokenCategory *category = NULL;
    IEnumSpObjectTokens *tokens = NULL;
    ISpObjectToken *chosen = NULL;
    ISpObjectToken *first = NULL;
    wchar_t *wanted = NULL;
    HRESULT hr;
    tts_error_t err = TTS_OK;
    int wanted_chinese = (wanted_utf8 == NULL || wanted_utf8[0] == '\0');

    if (!wanted_chinese) {
        wanted = tts_utf8_to_wide(wanted_utf8);
        if (wanted == NULL) return TTS_ERR_INVALID_ARGUMENT;
    }
    hr = CoCreateInstance(&CLSID_SpObjectTokenCategory, NULL, CLSCTX_ALL, &IID_ISpObjectTokenCategory, (void **)&category);
    if (FAILED(hr) || category == NULL) { free(wanted); return TTS_ERR_NOT_AVAILABLE; }
    hr = ISpObjectTokenCategory_SetId(category, SPCAT_VOICES, FALSE);
    if (SUCCEEDED(hr)) hr = ISpObjectTokenCategory_EnumTokens(category, NULL, NULL, &tokens);
    if (FAILED(hr) || tokens == NULL) {
        if (category != NULL) ISpObjectTokenCategory_Release(category);
        free(wanted);
        return TTS_ERR_NOT_AVAILABLE;
    }
    for (;;) {
        ISpObjectToken *token = NULL;
        ULONG fetched = 0u;
        hr = IEnumSpObjectTokens_Next(tokens, 1u, &token, &fetched);
        if (hr != S_OK || token == NULL || fetched == 0u) break;

        if (first == NULL) {
            ISpObjectToken_AddRef(token);
            first = token;
        }
        if (chosen == NULL) {
            wchar_t *desc = NULL;
            wchar_t *id = NULL;
            int match = 0;
            ISpObjectToken_GetStringValue(token, NULL, &desc);
            ISpObjectToken_GetId(token, &id);
            if (!wanted_chinese) {
                match = (desc != NULL && tts_contains_ci_w(desc, wanted)) || (id != NULL && tts_contains_ci_w(id, wanted));
            } else {
                match = (id != NULL && (tts_contains_ci_w(id, L"ZH-CN") || tts_contains_ci_w(id, L"ZH_CN") || tts_contains_ci_w(id, L"ZH-TW")))
                     || (desc != NULL && (tts_contains_ci_w(desc, L"Chinese") || wcsstr(desc, L"中文") != NULL || tts_contains_ci_w(desc, L"Huihui")));
            }
            if (match) { chosen = token; ISpObjectToken_AddRef(chosen); }
            if (desc != NULL) CoTaskMemFree(desc);
            if (id != NULL) CoTaskMemFree(id);
        }
        ISpObjectToken_Release(token);
        if (chosen != NULL && !wanted_chinese) break;
        if (chosen != NULL && wanted_chinese) break;
    }
    IEnumSpObjectTokens_Release(tokens);
    ISpObjectTokenCategory_Release(category);
    free(wanted);

    if (chosen == NULL) {
        if (!wanted_chinese) {
            if (first != NULL) ISpObjectToken_Release(first);
            return TTS_ERR_VOICE_NOT_FOUND;
        }
        chosen = first;
        first = NULL;
    }
    if (first != NULL) ISpObjectToken_Release(first);
    if (chosen == NULL) return TTS_ERR_NOT_AVAILABLE;

    hr = ISpVoice_SetVoice(voice, chosen);
    if (SUCCEEDED(hr)) {
        wchar_t *desc = NULL;
        if (SUCCEEDED(ISpObjectToken_GetStringValue(chosen, NULL, &desc)) && desc != NULL) {
            tts_wide_to_utf8(desc, out_name, out_cap);
            CoTaskMemFree(desc);
        } else {
            out_name[0] = '\0';
        }
    } else {
        err = TTS_ERR_SYNTHESIS;
    }
    ISpObjectToken_Release(chosen);
    return err;
}

tts_engine_t *tts_create(void) {
    tts_engine_t *engine = NULL;
    if (tts_create_ex(NULL, &engine) != TTS_OK) return NULL;
    return engine;
}

tts_error_t tts_create_ex(const tts_config_t *config, tts_engine_t **out_engine) {
    tts_engine_t *engine;
    const char *voice_name = NULL;
    int rate = 0, volume = 100;
    HRESULT hr;
    tts_error_t err;
    if (out_engine == NULL) return TTS_ERR_INVALID_ARGUMENT;
    *out_engine = NULL;
    if (config != NULL) {
        if (config->struct_size != 0u && config->struct_size != (uint32_t)sizeof(tts_config_t)) return TTS_ERR_INVALID_ARGUMENT;
        if (config->rate < -10 || config->rate > 10) return TTS_ERR_INVALID_ARGUMENT;
        if (config->volume < 0 || config->volume > 100) return TTS_ERR_INVALID_ARGUMENT;
        voice_name = config->voice_name;
        rate = config->rate;
        volume = config->volume == 0 ? 100 : config->volume;
    }
    engine = (tts_engine_t *)calloc(1u, sizeof(*engine));
    if (engine == NULL) return TTS_ERR_NO_MEMORY;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (hr == S_OK || hr == S_FALSE) {
        engine->com_initialized = 1;
    } else if (hr != RPC_E_CHANGED_MODE) {
        free(engine);
        return TTS_ERR_NOT_AVAILABLE;
    }
    hr = CoCreateInstance(&CLSID_SpVoice, NULL, CLSCTX_ALL, &IID_ISpVoice, (void **)&engine->voice);
    if (FAILED(hr) || engine->voice == NULL) {
        if (engine->com_initialized) CoUninitialize();
        free(engine);
        return TTS_ERR_NOT_AVAILABLE;
    }
    err = tts_choose_voice(engine->voice, voice_name, engine->voice_name, sizeof(engine->voice_name));
    if (err != TTS_OK) { tts_destroy(engine); return err; }
    hr = ISpVoice_SetRate(engine->voice, rate);
    if (SUCCEEDED(hr)) hr = ISpVoice_SetVolume(engine->voice, (USHORT)volume);
    if (FAILED(hr)) { tts_destroy(engine); return TTS_ERR_SYNTHESIS; }
    engine->rate = rate;
    engine->volume = volume;
    *out_engine = engine;
    return TTS_OK;
}

void tts_destroy(tts_engine_t *engine) {
    if (engine == NULL) return;
    if (engine->voice != NULL) {
        ISpVoice_Speak(engine->voice, NULL, SVSFPurgeBeforeSpeak, NULL);
        ISpVoice_Release(engine->voice);
        engine->voice = NULL;
    }
    if (engine->com_initialized) CoUninitialize();
    free(engine);
}

tts_error_t tts_speak(tts_engine_t *engine, const char *text, uint32_t flags) {
    wchar_t *wide;
    DWORD sapi_flags;
    HRESULT hr;
    if (engine == NULL || engine->voice == NULL || text == NULL || text[0] == '\0') return TTS_ERR_INVALID_ARGUMENT;
    if ((flags & ~(uint32_t)TTS_SPEAK_ASYNC) != 0u) return TTS_ERR_INVALID_ARGUMENT;
    wide = tts_utf8_to_wide(text);
    if (wide == NULL) return TTS_ERR_INVALID_ARGUMENT;
    sapi_flags = SVSFPurgeBeforeSpeak | ((flags & (uint32_t)TTS_SPEAK_ASYNC) != 0u ? SVSFlagsAsync : 0u);
    hr = ISpVoice_Speak(engine->voice, wide, sapi_flags, NULL);
    free(wide);
    return SUCCEEDED(hr) ? TTS_OK : TTS_ERR_SYNTHESIS;
}

tts_error_t tts_stop(tts_engine_t *engine) {
    HRESULT hr;
    if (engine == NULL || engine->voice == NULL) return TTS_ERR_INVALID_ARGUMENT;
    hr = ISpVoice_Speak(engine->voice, NULL, SVSFPurgeBeforeSpeak, NULL);
    return SUCCEEDED(hr) ? TTS_OK : TTS_ERR_SYNTHESIS;
}

int tts_is_speaking(const tts_engine_t *engine) {
    SPVOICESTATUS status;
    HRESULT hr;
    if (engine == NULL || engine->voice == NULL) return 0;
    memset(&status, 0, sizeof(status));
    hr = ISpVoice_GetStatus(engine->voice, &status, NULL);
    if (FAILED(hr)) return 0;
    return (status.dwRunningState & SPRS_IS_SPEAKING) ? 1 : 0;
}

tts_error_t tts_set_rate(tts_engine_t *engine, int rate) {
    HRESULT hr;
    if (engine == NULL || engine->voice == NULL || rate < -10 || rate > 10) return TTS_ERR_INVALID_ARGUMENT;
    hr = ISpVoice_SetRate(engine->voice, rate);
    if (FAILED(hr)) return TTS_ERR_SYNTHESIS;
    engine->rate = rate;
    return TTS_OK;
}

tts_error_t tts_set_volume(tts_engine_t *engine, int volume) {
    HRESULT hr;
    if (engine == NULL || engine->voice == NULL || volume < 0 || volume > 100) return TTS_ERR_INVALID_ARGUMENT;
    hr = ISpVoice_SetVolume(engine->voice, (USHORT)volume);
    if (FAILED(hr)) return TTS_ERR_SYNTHESIS;
    engine->volume = volume;
    return TTS_OK;
}

tts_error_t tts_get_info(const tts_engine_t *engine, tts_info_t *out) {
    if (engine == NULL || out == NULL) return TTS_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    memcpy(out->voice_name, engine->voice_name, sizeof(out->voice_name));
    out->voice_name[sizeof(out->voice_name) - 1u] = '\0';
    out->rate = engine->rate;
    out->volume = engine->volume;
    out->speaking = tts_is_speaking(engine);
    return TTS_OK;
}

tts_error_t tts_save_wav(tts_engine_t *engine, const char *text, const char *path) {
    wchar_t *wide_text = NULL;
    wchar_t *wide_path = NULL;
    ISpStream *stream = NULL;
    WAVEFORMATEX fmt;
    HRESULT hr, hr_speak = S_OK, hr_close = S_OK, hr_restore = S_OK;
    tts_error_t err = TTS_OK;
    if (engine == NULL || engine->voice == NULL || text == NULL || text[0] == '\0' || path == NULL || path[0] == '\0') return TTS_ERR_INVALID_ARGUMENT;
    wide_text = tts_utf8_to_wide(text);
    wide_path = tts_utf8_to_wide(path);
    if (wide_text == NULL || wide_path == NULL) { free(wide_text); free(wide_path); return TTS_ERR_INVALID_ARGUMENT; }

    /* Stop anything currently playing. */
    ISpVoice_Speak(engine->voice, NULL, SVSFPurgeBeforeSpeak, NULL);

    hr = CoCreateInstance(&CLSID_SpStream, NULL, CLSCTX_ALL, &IID_ISpStream, (void **)&stream);
    if (FAILED(hr) || stream == NULL) { err = TTS_ERR_NOT_AVAILABLE; goto done; }
    memset(&fmt, 0, sizeof(fmt));
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 1;
    fmt.nSamplesPerSec = TTS_WAV_SAMPLE_RATE;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 2;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * 2u;
    fmt.cbSize = 0;
    hr = ISpStream_BindToFile(stream, wide_path, SPFM_CREATE_ALWAYS, &TTS_WAVEFORMAT_GUID, &fmt, 0);
    if (FAILED(hr)) { err = TTS_ERR_IO; goto done; }
    hr = ISpVoice_SetOutput(engine->voice, (IUnknown *)stream, TRUE);
    if (FAILED(hr)) { err = TTS_ERR_SYNTHESIS; goto done; }
    hr_speak = ISpVoice_Speak(engine->voice, wide_text, SVSFPurgeBeforeSpeak, NULL);
    hr_restore = ISpVoice_SetOutput(engine->voice, NULL, TRUE);
    hr_close = ISpStream_Close(stream);
    if (FAILED(hr_speak) || FAILED(hr_restore)) err = TTS_ERR_SYNTHESIS;
    else if (FAILED(hr_close)) err = TTS_ERR_IO;

done:
    if (stream != NULL) ISpStream_Release(stream);
    free(wide_text);
    free(wide_path);
    return err;
}

#else /* !_WIN32 */

struct tts_engine { int unused; };

tts_engine_t *tts_create(void) { return NULL; }
tts_error_t tts_create_ex(const tts_config_t *config, tts_engine_t **out_engine) {
    (void)config;
    if (out_engine != NULL) *out_engine = NULL;
    return TTS_ERR_NOT_AVAILABLE;
}
void tts_destroy(tts_engine_t *engine) { (void)engine; }
tts_error_t tts_speak(tts_engine_t *engine, const char *text, uint32_t flags) { (void)engine; (void)text; (void)flags; return TTS_ERR_NOT_AVAILABLE; }
tts_error_t tts_stop(tts_engine_t *engine) { (void)engine; return TTS_ERR_NOT_AVAILABLE; }
int tts_is_speaking(const tts_engine_t *engine) { (void)engine; return 0; }
tts_error_t tts_set_rate(tts_engine_t *engine, int rate) { (void)engine; (void)rate; return TTS_ERR_NOT_AVAILABLE; }
tts_error_t tts_set_volume(tts_engine_t *engine, int volume) { (void)engine; (void)volume; return TTS_ERR_NOT_AVAILABLE; }
tts_error_t tts_get_info(const tts_engine_t *engine, tts_info_t *out) { (void)engine; (void)out; return TTS_ERR_NOT_AVAILABLE; }
tts_error_t tts_save_wav(tts_engine_t *engine, const char *text, const char *path) { (void)engine; (void)text; (void)path; return TTS_ERR_NOT_AVAILABLE; }

#endif
