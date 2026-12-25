/*
 * hwr_ort.c — PP-OCRv6 handwritten-character recognition backend.
 *
 * Recognition is performed by an unmodified third-party model
 * (PP-OCRv6 small recognition, PaddleOCR, Apache-2.0) executed by ONNX Runtime
 * (MIT). This file only renders strokes to the grayscale image the model expects,
 * feeds it through the ONNX Runtime C API, and decodes the per-class CTC
 * probabilities into a ranked candidate list. No recognition model is implemented
 * here.
 */
#ifdef _WIN32
#include "onnxruntime_c_api.h"
#include <windows.h>
#endif

#include "hwr_ort.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <wchar.h>
#endif

/* ----- Strokes -> image -> tensor constants (kept in sync with docs/hwr/DESIGN.md). ----- */
#define HWR_CANVAS 200
#define HWR_INK_SPAN 160.0
#define HWR_PEN_RADIUS 4.0
#define HWR_INPUT_H 48
#define HWR_INPUT_W 48
#define HWR_INPUT_CHANNELS 3
#define HWR_DEFAULT_MODEL_FILE L"ppocrv6_small_rec.onnx"
#define HWR_DEFAULT_DICT_FILE L"dict_v6.txt"
#define HWR_MODEL_DIR_IN_EXE L"models\\ppocrv6"
#ifndef HWR_DEFAULT_MODEL_DIR
#define HWR_DEFAULT_MODEL_DIR "models/ppocrv6"
#endif

typedef struct HwrDictEntry {
    char text[HWR_TEXT_CAP];
    uint32_t codepoint;
} HwrDictEntry;

typedef struct HwrScoredClass {
    uint32_t cls;
    float score;
    uint32_t codepoint;
} HwrScoredClass;

struct HwrBackend {
#ifdef _WIN32
    HMODULE dll;
    const OrtApi *api;
    OrtEnv *env;
    OrtSession *session;
    OrtMemoryInfo *memory_info;
    char *input_name;
    char *output_name;
#endif
    HwrDictEntry *dict;
    size_t dict_count;
    size_t classes;
};

/* ------------------------------------------------------------------------- */
/* Small portable helpers                                                    */
/* ------------------------------------------------------------------------- */

static char *hwr_dup_string(const char *text) {
    size_t n;
    char *copy;
    if (text == NULL) return NULL;
    n = strlen(text) + 1u;
    copy = (char *)malloc(n);
    if (copy != NULL) memcpy(copy, text, n);
    return copy;
}

static uint32_t hwr_utf8_decode_one(const unsigned char *s, size_t *consumed) {
    uint32_t cp = 0u;
    size_t n = 0u, i;
    if (s == NULL || s[0] == 0u) { *consumed = 0u; return 0u; }
    if (s[0] < 0x80u) { cp = s[0]; n = 1u; }
    else if ((s[0] & 0xE0u) == 0xC0u) { cp = (uint32_t)(s[0] & 0x1Fu); n = 2u; }
    else if ((s[0] & 0xF0u) == 0xE0u) { cp = (uint32_t)(s[0] & 0x0Fu); n = 3u; }
    else if ((s[0] & 0xF8u) == 0xF0u) { cp = (uint32_t)(s[0] & 0x07u); n = 4u; }
    else { *consumed = 0u; return 0u; }
    for (i = 1u; i < n; ++i) {
        if ((s[i] & 0xC0u) != 0x80u) { *consumed = 0u; return 0u; }
        cp = (cp << 6) | (uint32_t)(s[i] & 0x3Fu);
    }
    /* Reject overlong encodings and UTF-16 surrogates. */
    if ((n == 2u && cp < 0x80u) || (n == 3u && cp < 0x800u) || (n == 4u && cp < 0x10000u) ||
        (cp >= 0xD800u && cp <= 0xDFFFu) || cp > 0x10FFFFu) {
        *consumed = 0u;
        return 0u;
    }
    *consumed = n;
    return cp;
}

static int hwr_is_cjk(uint32_t cp) {
    return (cp >= 0x3400u && cp <= 0x4DBFu) || (cp >= 0x4E00u && cp <= 0x9FFFu);
}

/* ------------------------------------------------------------------------- */
/* Windows path resolution                                                   */
/* ------------------------------------------------------------------------- */
#ifdef _WIN32

static wchar_t *hwr_utf8_to_wide(const char *s) {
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

static int hwr_file_exists_w(const wchar_t *path) {
    DWORD attrs;
    if (path == NULL || path[0] == L'\0') return 0;
    attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0u;
}

static wchar_t *hwr_wide_join(const wchar_t *dir, const wchar_t *name) {
    size_t dl, nl, sep, total, i;
    wchar_t *out;
    if (dir == NULL || name == NULL) return NULL;
    dl = wcslen(dir);
    nl = wcslen(name);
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

/* Returns a newly allocated directory portion of path (including trailing separator), or L".". */
static wchar_t *hwr_wide_dirname(const wchar_t *path) {
    size_t n, cut;
    wchar_t *out;
    if (path == NULL) return NULL;
    n = wcslen(path);
    cut = n;
    while (cut > 0u && path[cut - 1u] != L'\\' && path[cut - 1u] != L'/') --cut;
    if (cut == 0u) {
        out = (wchar_t *)malloc(2u * sizeof(wchar_t));
        if (out == NULL) return NULL;
        out[0] = L'.'; out[1] = L'\0';
        return out;
    }
    out = (wchar_t *)malloc((cut + 1u) * sizeof(wchar_t));
    if (out == NULL) return NULL;
    memcpy(out, path, cut * sizeof(wchar_t));
    out[cut] = L'\0';
    return out;
}

static wchar_t *hwr_get_exe_dir(void) {
    size_t cap = 512u;
    for (;;) {
        wchar_t *buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
        DWORD n;
        wchar_t *dir;
        if (buf == NULL) return NULL;
        n = GetModuleFileNameW(NULL, buf, (DWORD)cap);
        if (n == 0u) { free(buf); return NULL; }
        if ((size_t)n + 1u < cap) {
            dir = hwr_wide_dirname(buf);
            free(buf);
            return dir;
        }
        free(buf);
        if (cap >= 32768u) return NULL;
        cap *= 2u;
    }
}

static wchar_t *hwr_get_cwd_w(void) {
    size_t cap = 512u;
    for (;;) {
        wchar_t *buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
        DWORD n;
        if (buf == NULL) return NULL;
        n = GetCurrentDirectoryW((DWORD)cap, buf);
        if (n == 0u) { free(buf); return NULL; }
        if ((size_t)n < cap) return buf;
        free(buf);
        if (cap >= 32768u || (size_t)n + 1u > cap) {
            cap = (size_t)n + 1u;
        } else {
            cap *= 2u;
        }
        if (cap > 65536u) return NULL;
    }
}

/* Returns a newly allocated value of a wide environment variable, or NULL when unset/empty. */
static wchar_t *hwr_get_env_w(const wchar_t *name) {
    DWORD needed = GetEnvironmentVariableW(name, NULL, 0u);
    wchar_t *buf;
    if (needed == 0u) return NULL;
    buf = (wchar_t *)malloc((size_t)needed * sizeof(wchar_t));
    if (buf == NULL) return NULL;
    if (GetEnvironmentVariableW(name, buf, needed) == 0u) { free(buf); return NULL; }
    if (buf[0] == L'\0') { free(buf); return NULL; }
    return buf;
}

static wchar_t *hwr_as_wcs_dup(const wchar_t *s) {
    size_t n;
    wchar_t *out;
    if (s == NULL) return NULL;
    n = wcslen(s) + 1u;
    out = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (out != NULL) memcpy(out, s, n * sizeof(wchar_t));
    return out;
}

typedef struct HwrResolvedPaths {
    wchar_t *model;
    wchar_t *dict;
    wchar_t *runtime; /* NULL = let Windows search onnxruntime.dll */
} HwrResolvedPaths;

static void hwr_resolved_free(HwrResolvedPaths *paths) {
    if (paths == NULL) return;
    free(paths->model); free(paths->dict); free(paths->runtime);
    paths->model = NULL; paths->dict = NULL; paths->runtime = NULL;
}

static int hwr_try_pair(const wchar_t *model, const wchar_t *dict, HwrResolvedPaths *out) {
    if (hwr_file_exists_w(model) && hwr_file_exists_w(dict)) {
        out->model = hwr_as_wcs_dup(model);
        out->dict = hwr_as_wcs_dup(dict);
        if (out->model == NULL || out->dict == NULL) {
            free(out->model); free(out->dict); out->model = NULL; out->dict = NULL;
            return 0;
        }
        return 1;
    }
    return 0;
}

static int hwr_try_dir(const wchar_t *dir, HwrResolvedPaths *out) {
    wchar_t *model, *dict;
    int ok;
    if (dir == NULL) return 0;
    model = hwr_wide_join(dir, HWR_DEFAULT_MODEL_FILE);
    dict = hwr_wide_join(dir, HWR_DEFAULT_DICT_FILE);
    ok = (model != NULL && dict != NULL) ? hwr_try_pair(model, dict, out) : 0;
    free(model); free(dict);
    return ok;
}

/*
 * Resolve model/dictionary/runtime paths. Explicit UTF-8 arguments take priority.
 * Returns 1 on success, 0 when the model or dictionary could not be located,
 * -1 on invalid argument or out-of-memory.
 */
static int hwr_resolve_paths(const char *model_utf8, const char *dict_utf8, const char *runtime_utf8,
                             HwrResolvedPaths *out) {
    wchar_t *model_w = NULL, *dict_w = NULL, *env_model = NULL, *env_dict = NULL;
    int status = 0;
    memset(out, 0, sizeof(*out));

    if (runtime_utf8 != NULL) {
        if (runtime_utf8[0] == '\0') return -1;
        out->runtime = hwr_utf8_to_wide(runtime_utf8);
        if (out->runtime == NULL) return -1;
    } else {
        out->runtime = hwr_get_env_w(L"HWR_ORT_DLL");
    }

    if (model_utf8 != NULL && model_utf8[0] != '\0') {
        model_w = hwr_utf8_to_wide(model_utf8);
        if (model_w == NULL) { status = -1; goto done; }
        if (dict_utf8 != NULL && dict_utf8[0] != '\0') {
            dict_w = hwr_utf8_to_wide(dict_utf8);
            if (dict_w == NULL) { status = -1; goto done; }
        } else {
            wchar_t *dir = hwr_wide_dirname(model_w);
            dict_w = hwr_wide_join(dir, HWR_DEFAULT_DICT_FILE);
            free(dir);
            if (dict_w == NULL) { status = -1; goto done; }
        }
        if (hwr_try_pair(model_w, dict_w, out)) { status = 1; goto done; }
        status = 0;
        goto done;
    }
    if (dict_utf8 != NULL && dict_utf8[0] != '\0') {
        dict_w = hwr_utf8_to_wide(dict_utf8);
        if (dict_w == NULL) { status = -1; goto done; }
        {
            wchar_t *dir = hwr_wide_dirname(dict_w);
            model_w = hwr_wide_join(dir, HWR_DEFAULT_MODEL_FILE);
            free(dir);
            if (model_w == NULL) { status = -1; goto done; }
        }
        if (hwr_try_pair(model_w, dict_w, out)) { status = 1; goto done; }
        status = 0;
        goto done;
    }

    /* Automatic search: environment overrides first. */
    env_model = hwr_get_env_w(L"HWR_PPOCR_MODEL");
    env_dict = hwr_get_env_w(L"HWR_PPOCR_DICT");
    if (env_model != NULL) {
        if (env_dict == NULL) {
            wchar_t *dir = hwr_wide_dirname(env_model);
            env_dict = hwr_wide_join(dir, HWR_DEFAULT_DICT_FILE);
            free(dir);
            if (env_dict == NULL) { status = -1; goto done; }
        }
        if (hwr_try_pair(env_model, env_dict, out)) { status = 1; goto done; }
        status = 0;
        goto done; /* explicit override that does not exist is an error, not a cue to search elsewhere */
    }
    if (env_dict != NULL) {
        wchar_t *dir = hwr_wide_dirname(env_dict);
        env_model = hwr_wide_join(dir, HWR_DEFAULT_MODEL_FILE);
        free(dir);
        if (env_model == NULL) { status = -1; goto done; }
        if (hwr_try_pair(env_model, env_dict, out)) { status = 1; goto done; }
        status = 0;
        goto done;
    }
    {
        wchar_t *exe_dir = hwr_get_exe_dir();
        wchar_t *cwd = hwr_get_cwd_w();
        wchar_t *default_dir = hwr_utf8_to_wide(HWR_DEFAULT_MODEL_DIR);
        const wchar_t *rel_dirs[] = { L"models\\ppocrv6", L"..\\..\\models\\ppocrv6", L"..\\..\\..\\models\\ppocrv6" };
        size_t i;
        wchar_t *candidate;
        if (exe_dir != NULL) {
            candidate = hwr_wide_join(exe_dir, HWR_MODEL_DIR_IN_EXE);
            if (hwr_try_dir(candidate, out)) status = 1;
            free(candidate);
            if (status == 1) { free(exe_dir); free(cwd); free(default_dir); goto done; }
            for (i = 0u; i < sizeof(rel_dirs) / sizeof(rel_dirs[0]); ++i) {
                candidate = hwr_wide_join(exe_dir, rel_dirs[i]);
                if (hwr_try_dir(candidate, out)) status = 1;
                free(candidate);
                if (status == 1) { free(exe_dir); free(cwd); free(default_dir); goto done; }
            }
            if (hwr_try_dir(exe_dir, out)) { free(exe_dir); free(cwd); free(default_dir); status = 1; goto done; }
        }
        if (cwd != NULL) {
            candidate = hwr_wide_join(cwd, HWR_MODEL_DIR_IN_EXE);
            if (hwr_try_dir(candidate, out)) status = 1;
            free(candidate);
            if (status == 1) { free(exe_dir); free(cwd); free(default_dir); goto done; }
            if (hwr_try_dir(cwd, out)) { free(exe_dir); free(cwd); free(default_dir); status = 1; goto done; }
        }
        if (hwr_try_dir(default_dir, out)) { status = 1; }
        free(exe_dir); free(cwd); free(default_dir);
    }

done:
    free(model_w); free(dict_w); free(env_model); free(env_dict);
    if (status != 1) hwr_resolved_free(out);
    return status;
}

/* ------------------------------------------------------------------------- */
/* Dictionary                                                                */
/* ------------------------------------------------------------------------- */

static int hwr_load_dictionary(const wchar_t *path, HwrDictEntry **out_entries, size_t *out_count) {
    FILE *file = NULL;
    HwrDictEntry *entries = NULL;
    size_t count = 0u, capacity = 0u;
    char line[64];
    *out_entries = NULL; *out_count = 0u;
    file = _wfopen(path, L"rb");
    if (file == NULL) return 0;
    while (fgets(line, (int)sizeof(line), file) != NULL) {
        size_t len = strlen(line), consumed = 0u;
        uint32_t cp;
        if (len > 0u && line[len - 1u] == '\n') { line[--len] = '\0'; }
        if (len > 0u && line[len - 1u] == '\r') { line[--len] = '\0'; }
        if (len == 0u) continue;
        if (len > HWR_TEXT_CAP - 1u) { fclose(file); free(entries); return 0; } /* no trailing newline: line too long */
        cp = hwr_utf8_decode_one((const unsigned char *)line, &consumed);
        if (cp == 0u || consumed != len) { fclose(file); free(entries); return 0; }
        if (count == capacity) {
            size_t next_capacity = capacity == 0u ? 1024u : capacity * 2u;
            HwrDictEntry *next = (HwrDictEntry *)realloc(entries, next_capacity * sizeof(*entries));
            if (next == NULL) { fclose(file); free(entries); return 0; }
            entries = next; capacity = next_capacity;
        }
        memset(&entries[count], 0, sizeof(entries[count]));
        memcpy(entries[count].text, line, len);
        entries[count].codepoint = cp;
        ++count;
    }
    if (ferror(file) != 0) { fclose(file); free(entries); return 0; }
    fclose(file);
    if (count == 0u) { free(entries); return 0; }
    *out_entries = entries; *out_count = count;
    return 1;
}

/* ------------------------------------------------------------------------- */
/* ONNX Runtime session                                                      */
/* ------------------------------------------------------------------------- */

static void hwr_backend_destroy_partial(HwrBackend *backend) {
    if (backend == NULL) return;
    if (backend->api != NULL) {
        if (backend->memory_info != NULL) backend->api->ReleaseMemoryInfo(backend->memory_info);
        if (backend->session != NULL) backend->api->ReleaseSession(backend->session);
        if (backend->env != NULL) backend->api->ReleaseEnv(backend->env);
    }
    if (backend->dll != NULL) FreeLibrary(backend->dll);
    free(backend->input_name); free(backend->output_name); free(backend->dict);
    free(backend);
}

static wchar_t *hwr_get_exe_path(void) {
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

static HMODULE hwr_load_runtime(const wchar_t *explicit_path) {
    HMODULE dll;
    if (explicit_path != NULL) return LoadLibraryW(explicit_path);
    dll = LoadLibraryW(L"onnxruntime.dll");
    if (dll != NULL) return dll;
    {
        wchar_t *exe = hwr_get_exe_path();
        wchar_t *dir;
        wchar_t *candidate;
        if (exe != NULL) {
            dir = hwr_wide_dirname(exe);
            free(exe);
            if (dir != NULL) {
                candidate = hwr_wide_join(dir, L"onnxruntime.dll");
                if (candidate != NULL) { dll = LoadLibraryW(candidate); free(candidate); }
                if (dll == NULL) {
                    candidate = hwr_wide_join(dir, L"..\\..\\third_party\\onnxruntime\\bin\\onnxruntime.dll");
                    if (candidate != NULL) { dll = LoadLibraryW(candidate); free(candidate); }
                }
                free(dir);
            }
        }
    }
    return dll;
}

/* Check that the tensor described by info has the expected rank and fixed dimensions. */
/* expected[i] < 0 means that dimension is dynamic and accepted as-is. */
static int hwr_tensor_dims_match(const OrtApi *api, const OrtTensorTypeAndShapeInfo *info,
                                 const int64_t *expected, size_t rank) {
    size_t ndim = 0u, i;
    int64_t dims[8];
    if (api->GetDimensionsCount(info, &ndim) != NULL) return 0;
    if (ndim != rank || ndim > 8u) return 0;
    memset(dims, 0, sizeof(dims));
    if (api->GetDimensions(info, dims, rank) != NULL) return 0;
    for (i = 0u; i < rank; ++i) {
        if (expected[i] >= 0 && dims[i] != expected[i]) return 0;
    }
    return 1;
}

hwr_error_t hwr_backend_create(const char *model_path, const char *dict_path,
                               const char *runtime_path, int threads, HwrBackend **out) {
    HwrBackend *backend;
    HwrResolvedPaths paths;
    int resolved;
    if (out == NULL) return HWR_ERR_INVALID_ARGUMENT;
    *out = NULL;
    if (threads < 0) return HWR_ERR_INVALID_ARGUMENT;
    resolved = hwr_resolve_paths(model_path, dict_path, runtime_path, &paths);
    if (resolved < 0) return HWR_ERR_INVALID_ARGUMENT;
    if (resolved == 0) return HWR_ERR_MODEL;

    backend = (HwrBackend *)calloc(1u, sizeof(*backend));
    if (backend == NULL) { hwr_resolved_free(&paths); return HWR_ERR_NO_MEMORY; }

    if (!hwr_load_dictionary(paths.dict, &backend->dict, &backend->dict_count)) {
        hwr_resolved_free(&paths);
        hwr_backend_destroy_partial(backend);
        return HWR_ERR_MODEL;
    }
    backend->classes = backend->dict_count + 2u;

    backend->dll = hwr_load_runtime(paths.runtime);
    if (backend->dll == NULL) {
        hwr_resolved_free(&paths);
        hwr_backend_destroy_partial(backend);
        return HWR_ERR_BACKEND;
    }
    {
        typedef const OrtApiBase *(ORT_API_CALL *OrtGetApiBaseFn)(void);
        union { FARPROC proc; OrtGetApiBaseFn fn; } entry;
        const OrtApiBase *api_base;
        entry.proc = GetProcAddress(backend->dll, "OrtGetApiBase");
        if (entry.proc == NULL) { hwr_resolved_free(&paths); hwr_backend_destroy_partial(backend); return HWR_ERR_BACKEND; }
        api_base = entry.fn();
        backend->api = api_base != NULL ? api_base->GetApi(ORT_API_VERSION) : NULL;
        if (backend->api == NULL) { hwr_resolved_free(&paths); hwr_backend_destroy_partial(backend); return HWR_ERR_BACKEND; }
    }

    {
        const OrtApi *api = backend->api;
        OrtStatus *status = NULL;
        OrtSessionOptions *options = NULL;
        OrtAllocator *allocator = NULL;
        char *temp_input = NULL, *temp_output = NULL;
        size_t input_count = 0u, output_count = 0u;
        int ok = 0;

        status = api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "hwr", &backend->env);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        status = api->CreateSessionOptions(&options);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        if (threads > 0) {
            status = api->SetIntraOpNumThreads(options, threads);
            if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        }
        status = api->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        status = api->CreateSession(backend->env, paths.model, options, &backend->session);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }

        status = api->GetAllocatorWithDefaultOptions(&allocator);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        status = api->SessionGetInputCount(backend->session, &input_count);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        status = api->SessionGetOutputCount(backend->session, &output_count);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        if (input_count != 1u || output_count != 1u) goto session_done;

        status = api->SessionGetInputName(backend->session, 0u, allocator, &temp_input);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        status = api->SessionGetOutputName(backend->session, 0u, allocator, &temp_output);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        backend->input_name = hwr_dup_string(temp_input);
        backend->output_name = hwr_dup_string(temp_output);
        if (backend->input_name == NULL || backend->output_name == NULL) goto session_done;

        /* Validate model I/O shapes: input [N,3,48,48], output [N,T,dict_count+2]. */
        {
            OrtTypeInfo *type_info = NULL;
            const OrtTensorTypeAndShapeInfo *tensor_info = NULL;
            const int64_t expected_in[4] = { -1, 3, HWR_INPUT_H, -1 }; /* batch and width are dynamic */
            const int64_t expected_out[3] = { -1, -1, (int64_t)backend->classes }; /* batch/time may be dynamic */
            int input_ok = 0, output_ok = 0;

            status = api->SessionGetInputTypeInfo(backend->session, 0u, &type_info);
            if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
            status = api->CastTypeInfoToTensorInfo(type_info, &tensor_info);
            if (status != NULL) { api->ReleaseStatus(status); api->ReleaseTypeInfo(type_info); goto session_done; }
            input_ok = hwr_tensor_dims_match(api, tensor_info, expected_in, 4u);
            api->ReleaseTypeInfo(type_info);
            type_info = NULL; tensor_info = NULL;

            status = api->SessionGetOutputTypeInfo(backend->session, 0u, &type_info);
            if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
            status = api->CastTypeInfoToTensorInfo(type_info, &tensor_info);
            if (status != NULL) { api->ReleaseStatus(status); api->ReleaseTypeInfo(type_info); goto session_done; }
            output_ok = hwr_tensor_dims_match(api, tensor_info, expected_out, 3u);
            api->ReleaseTypeInfo(type_info);
            if (!input_ok || !output_ok) goto session_done;
        }

        status = api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &backend->memory_info);
        if (status != NULL) { api->ReleaseStatus(status); goto session_done; }
        ok = 1;
session_done:
        if (temp_input != NULL && allocator != NULL) api->AllocatorFree(allocator, temp_input);
        if (temp_output != NULL && allocator != NULL) api->AllocatorFree(allocator, temp_output);
        if (options != NULL) api->ReleaseSessionOptions(options);
        hwr_resolved_free(&paths);
        if (!ok) {
            hwr_backend_destroy_partial(backend);
            return HWR_ERR_MODEL;
        }
    }
    *out = backend;
    return HWR_OK;
}

void hwr_backend_destroy(HwrBackend *backend) {
    hwr_backend_destroy_partial(backend);
}

/* ------------------------------------------------------------------------- */
/* Stroke rendering and model execution                                      */
/* ------------------------------------------------------------------------- */

/* Darken one round-capped segment (capsule) on the white canvas with 1px soft coverage. */
static void hwr_stamp_segment(unsigned char *canvas, double x0, double y0, double x1, double y1, double radius) {
    double dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    int min_x = (int)floor((x0 < x1 ? x0 : x1) - radius - 1.0);
    int max_x = (int)ceil((x0 > x1 ? x0 : x1) + radius + 1.0);
    int min_y = (int)floor((y0 < y1 ? y0 : y1) - radius - 1.0);
    int max_y = (int)ceil((y0 > y1 ? y0 : y1) + radius + 1.0);
    int px, py;
    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x > HWR_CANVAS - 1) max_x = HWR_CANVAS - 1;
    if (max_y > HWR_CANVAS - 1) max_y = HWR_CANVAS - 1;
    for (py = min_y; py <= max_y; ++py) {
        double cy = (double)py + 0.5;
        for (px = min_x; px <= max_x; ++px) {
            double cx = (double)px + 0.5;
            double t = len2 > 1e-12 ? ((cx - x0) * dx + (cy - y0) * dy) / len2 : 0.0;
            double nx, ny, ddx, ddy, dist, coverage;
            int value;
            unsigned char *cell;
            if (t < 0.0) t = 0.0; else if (t > 1.0) t = 1.0;
            nx = x0 + t * dx; ny = y0 + t * dy;
            ddx = cx - nx; ddy = cy - ny;
            dist = sqrt(ddx * ddx + ddy * ddy);
            coverage = radius + 0.5 - dist;
            if (coverage <= 0.0) continue;
            if (coverage > 1.0) coverage = 1.0;
            value = (int)(255.0 * (1.0 - coverage) + 0.5);
            cell = &canvas[py * HWR_CANVAS + px];
            if (value < (int)*cell) *cell = (unsigned char)value;
        }
    }
}

/* Render normalized strokes into a NCHW float tensor [3,48,48] with values in [-1,1]. */
static void hwr_render_tensor(const hwr_stroke_t *strokes, size_t stroke_count, float *tensor) {
    unsigned char canvas[HWR_CANVAS * HWR_CANVAS];
    double min_x = 0.0, max_x = 0.0, min_y = 0.0, max_y = 0.0;
    double width, height, span, scale, off_x, off_y;
    size_t i, j;
    int ox, oy, channel;

    for (i = 0u; i < stroke_count; ++i) {
        for (j = 0u; j < strokes[i].point_count; ++j) {
            double x = (double)strokes[i].points[j].x;
            double y = (double)strokes[i].points[j].y;
            if (i == 0u && j == 0u) { min_x = max_x = x; min_y = max_y = y; }
            else {
                if (x < min_x) min_x = x;
                if (x > max_x) max_x = x;
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
            }
        }
    }
    width = max_x - min_x;
    height = max_y - min_y;
    span = width > height ? width : height;
    scale = span > 1e-9 ? HWR_INK_SPAN / span : 1.0;
    off_x = ((double)HWR_CANVAS - width * scale) * 0.5 - min_x * scale;
    off_y = ((double)HWR_CANVAS - height * scale) * 0.5 - min_y * scale;

    memset(canvas, 255, sizeof(canvas));
    for (i = 0u; i < stroke_count; ++i) {
        const hwr_stroke_t *stroke = &strokes[i];
        double px, py;
        px = (double)stroke->points[0].x * scale + off_x;
        py = (double)stroke->points[0].y * scale + off_y;
        if (stroke->point_count == 1u) {
            hwr_stamp_segment(canvas, px, py, px, py, HWR_PEN_RADIUS);
            continue;
        }
        for (j = 1u; j < stroke->point_count; ++j) {
            double qx = (double)stroke->points[j].x * scale + off_x;
            double qy = (double)stroke->points[j].y * scale + off_y;
            hwr_stamp_segment(canvas, px, py, qx, qy, HWR_PEN_RADIUS);
            px = qx; py = qy;
        }
    }

    /* Bilinear resize 200x200 -> 48x48 (pixel-center aligned), normalize to [-1,1], replicate 3 channels. */
    for (oy = 0; oy < HWR_INPUT_H; ++oy) {
        double sy = ((double)oy + 0.5) * ((double)HWR_CANVAS / (double)HWR_INPUT_H) - 0.5;
        int y0, y1;
        double fy;
        if (sy < 0.0) sy = 0.0;
        if (sy > (double)(HWR_CANVAS - 1)) sy = (double)(HWR_CANVAS - 1);
        y0 = (int)floor(sy);
        fy = sy - (double)y0;
        y1 = y0 + 1 < HWR_CANVAS ? y0 + 1 : y0;
        for (ox = 0; ox < HWR_INPUT_W; ++ox) {
            double sx = ((double)ox + 0.5) * ((double)HWR_CANVAS / (double)HWR_INPUT_W) - 0.5;
            int x0, x1;
            double fx, top, bottom, value;
            float normalized;
            if (sx < 0.0) sx = 0.0;
            if (sx > (double)(HWR_CANVAS - 1)) sx = (double)(HWR_CANVAS - 1);
            x0 = (int)floor(sx);
            fx = sx - (double)x0;
            x1 = x0 + 1 < HWR_CANVAS ? x0 + 1 : x0;
            top = ((double)canvas[y0 * HWR_CANVAS + x0] * (1.0 - fx)) + ((double)canvas[y0 * HWR_CANVAS + x1] * fx);
            bottom = ((double)canvas[y1 * HWR_CANVAS + x0] * (1.0 - fx)) + ((double)canvas[y1 * HWR_CANVAS + x1] * fx);
            value = top * (1.0 - fy) + bottom * fy;
            normalized = (float)(value / 127.5 - 1.0);
            for (channel = 0; channel < HWR_INPUT_CHANNELS; ++channel) {
                tensor[(size_t)channel * (size_t)(HWR_INPUT_H * HWR_INPUT_W) + (size_t)(oy * HWR_INPUT_W + ox)] = normalized;
            }
        }
    }
}

static int hwr_compare_scored(const void *left, const void *right) {
    const HwrScoredClass *a = (const HwrScoredClass *)left;
    const HwrScoredClass *b = (const HwrScoredClass *)right;
    if (a->score != b->score) return a->score > b->score ? -1 : 1;
    if (a->cls != b->cls) return a->cls < b->cls ? -1 : 1;
    return 0;
}

static hwr_error_t hwr_validate_strokes(const hwr_stroke_t *strokes, size_t stroke_count) {
    size_t i, j;
    if (strokes == NULL) return HWR_ERR_INVALID_ARGUMENT;
    if (stroke_count == 0u) return HWR_ERR_NO_STROKES;
    if (stroke_count > HWR_MAX_STROKES) return HWR_ERR_TOO_MANY_STROKES;
    for (i = 0u; i < stroke_count; ++i) {
        const hwr_stroke_t *stroke = &strokes[i];
        if (stroke->points == NULL || stroke->point_count == 0u || stroke->point_count > HWR_MAX_STROKE_POINTS) {
            return HWR_ERR_INVALID_STROKE;
        }
        for (j = 0u; j < stroke->point_count; ++j) {
            if (!isfinite(stroke->points[j].x) || !isfinite(stroke->points[j].y)) return HWR_ERR_INVALID_STROKE;
        }
    }
    return HWR_OK;
}

hwr_error_t hwr_backend_recognize(HwrBackend *backend, const hwr_stroke_t *strokes, size_t stroke_count,
                                  size_t max_candidates, HwrBackendFilter filter, void *filter_user,
                                  hwr_candidate_t *items, size_t *out_count) {
    const OrtApi *api;
    float tensor[(size_t)HWR_INPUT_CHANNELS * HWR_INPUT_H * HWR_INPUT_W];
    OrtValue *input_value = NULL;
    OrtValue *output_value = NULL;
    OrtTensorTypeAndShapeInfo *shape_info = NULL;
    OrtStatus *status = NULL;
    const float *probabilities;
    HwrScoredClass *scored = NULL;
    size_t scored_count = 0u, i, take, t;
    int64_t out_shape[8];
    size_t out_rank = 0u, element_count = 0u;
    size_t classes, time_steps;
    hwr_error_t err;

    if (out_count == NULL || items == NULL) return HWR_ERR_INVALID_ARGUMENT;
    *out_count = 0u;
    if (backend == NULL || backend->session == NULL || max_candidates == 0u) return HWR_ERR_INVALID_ARGUMENT;
    err = hwr_validate_strokes(strokes, stroke_count);
    if (err != HWR_OK) return err;

    api = backend->api;
    classes = backend->classes;
    hwr_render_tensor(strokes, stroke_count, tensor);

    {
        const int64_t shape[4] = { 1, HWR_INPUT_CHANNELS, HWR_INPUT_H, HWR_INPUT_W };
        status = api->CreateTensorWithDataAsOrtValue(backend->memory_info, tensor, sizeof(tensor), shape, 4u,
                                                     ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &input_value);
        if (status != NULL) { api->ReleaseStatus(status); return HWR_ERR_MODEL; }
    }
    {
        const char *input_names[1] = { backend->input_name };
        const char *output_names[1] = { backend->output_name };
        status = api->Run(backend->session, NULL, input_names, (const OrtValue *const *)&input_value, 1u,
                          output_names, 1u, &output_value);
        if (status != NULL) {
            api->ReleaseStatus(status);
            api->ReleaseValue(input_value);
            return HWR_ERR_MODEL;
        }
    }
    status = api->GetTensorTypeAndShape(output_value, &shape_info);
    if (status != NULL) { api->ReleaseStatus(status); goto model_error; }
    status = api->GetDimensionsCount(shape_info, &out_rank);
    if (status != NULL) { api->ReleaseStatus(status); goto model_error; }
    if (out_rank != 3u || out_rank > 8u) goto model_error;
    memset(out_shape, 0, sizeof(out_shape));
    status = api->GetDimensions(shape_info, out_shape, out_rank);
    if (status != NULL) { api->ReleaseStatus(status); goto model_error; }
    if (out_shape[0] != 1 || out_shape[1] < 1 || (uint64_t)out_shape[2] != (uint64_t)classes) goto model_error;
    time_steps = (size_t)out_shape[1];
    status = api->GetTensorShapeElementCount(shape_info, &element_count);
    if (status != NULL) { api->ReleaseStatus(status); goto model_error; }
    if (element_count != time_steps * classes) goto model_error;
    status = api->GetTensorMutableData(output_value, (void **)&probabilities);
    if (status != NULL) { api->ReleaseStatus(status); goto model_error; }

    scored = (HwrScoredClass *)malloc(classes * sizeof(*scored));
    if (scored == NULL) { err = HWR_ERR_NO_MEMORY; goto cleanup; }
    for (i = 1u; i + 1u < classes; ++i) {
        const HwrDictEntry *entry = &backend->dict[i - 1u];
        float best;
        if (!hwr_is_cjk(entry->codepoint)) continue;
        if (filter != NULL && filter(filter_user, entry->codepoint) == 0) continue;
        best = probabilities[i];
        for (t = 1u; t < time_steps; ++t) {
            float value = probabilities[t * classes + i];
            if (value > best) best = value;
        }
        scored[scored_count].cls = (uint32_t)i;
        scored[scored_count].score = best;
        scored[scored_count].codepoint = entry->codepoint;
        ++scored_count;
    }
    if (scored_count > 1u) qsort(scored, scored_count, sizeof(*scored), hwr_compare_scored);
    take = scored_count < max_candidates ? scored_count : max_candidates;
    for (i = 0u; i < take; ++i) {
        const HwrDictEntry *entry = &backend->dict[scored[i].cls - 1u];
        double score = (double)scored[i].score;
        hwr_candidate_t *dst = &items[i];
        memset(dst, 0, sizeof(*dst));
        memcpy(dst->text, entry->text, sizeof(dst->text));
        dst->text[HWR_TEXT_CAP - 1] = '\0';
        dst->codepoint = entry->codepoint;
        if (score < 0.0) score = 0.0;
        if (score > 1.0) score = 1.0;
        dst->score = score;
        dst->distance = 1.0 - score;
    }
    *out_count = take;
    err = HWR_OK;

cleanup:
    free(scored);
    api->ReleaseTensorTypeAndShapeInfo(shape_info);
    api->ReleaseValue(output_value);
    api->ReleaseValue(input_value);
    return err;

model_error:
    free(scored);
    if (shape_info != NULL) api->ReleaseTensorTypeAndShapeInfo(shape_info);
    if (output_value != NULL) api->ReleaseValue(output_value);
    if (input_value != NULL) api->ReleaseValue(input_value);
    return HWR_ERR_MODEL;
}

#else /* !_WIN32 */

hwr_error_t hwr_backend_create(const char *model_path, const char *dict_path,
                               const char *runtime_path, int threads, HwrBackend **out) {
    (void)model_path; (void)dict_path; (void)runtime_path; (void)threads;
    if (out != NULL) *out = NULL;
    return HWR_ERR_BACKEND;
}

void hwr_backend_destroy(HwrBackend *backend) { (void)backend; }

hwr_error_t hwr_backend_recognize(HwrBackend *backend, const hwr_stroke_t *strokes, size_t stroke_count,
                                  size_t max_candidates, HwrBackendFilter filter, void *filter_user,
                                  hwr_candidate_t *items, size_t *out_count) {
    (void)backend; (void)strokes; (void)stroke_count; (void)max_candidates; (void)filter; (void)filter_user; (void)items;
    if (out_count != NULL) *out_count = 0u;
    return HWR_ERR_BACKEND;
}

#endif /* _WIN32 */
