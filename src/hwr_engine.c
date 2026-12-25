#include "hwr_internal.h"

#include <stdlib.h>
#include <string.h>

#include "hwr_templates.inc"

/* 返回模板字符的 Unicode 码点（UTF-8 单字）。 */
static uint32_t hwr_template_codepoint(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    if (p[0] < 0x80u) return (uint32_t)p[0];
    if ((p[0] & 0xE0u) == 0xC0u && p[1] != 0u) {
        return ((uint32_t)(p[0] & 0x1Fu) << 6) | (uint32_t)(p[1] & 0x3Fu);
    }
    if ((p[0] & 0xF0u) == 0xE0u && p[1] != 0u && p[2] != 0u) {
        return ((uint32_t)(p[0] & 0x0Fu) << 12) | ((uint32_t)(p[1] & 0x3Fu) << 6) | (uint32_t)(p[2] & 0x3Fu);
    }
    return 0u;
}

/* 在 3500 字模板库中查码点对应的笔画数；未收录返回 0。 */
static uint32_t hwr_lookup_stroke_count(uint32_t codepoint) {
    size_t i;
    for (i = 0u; i < (size_t)HWR_TEMPLATE_COUNT; ++i) {
        if (hwr_template_codepoint(HWR_TEMPLATES[i].text) == codepoint) return (uint32_t)HWR_TEMPLATES[i].stroke_count;
    }
    return 0u;
}

typedef struct HwrAcceptContext {
    int exact_only;
    size_t input_strokes;
} HwrAcceptContext;

static int hwr_accept_codepoint(void *user, uint32_t codepoint) {
    const HwrAcceptContext *context = (const HwrAcceptContext *)user;
    if (context == NULL || context->exact_only == 0) return 1;
    {
        uint32_t strokes = hwr_lookup_stroke_count(codepoint);
        return strokes != 0u && (size_t)strokes == context->input_strokes;
    }
}

static hwr_error_t hwr_parse_options(const hwr_options_t *options, uint32_t *flags, int *max_candidates) {
    *flags = 0u;
    *max_candidates = HWR_DEFAULT_MAX_CANDIDATES;
    if (options == NULL) return HWR_OK;
    if (options->struct_size != 0u && options->struct_size != (uint32_t)sizeof(hwr_options_t)) {
        return HWR_ERR_INVALID_ARGUMENT;
    }
    if ((options->flags & ~(uint32_t)HWR_QUERY_EXACT_STROKES_ONLY) != 0u) {
        return HWR_ERR_INVALID_ARGUMENT;
    }
    *flags = options->flags;
    if (options->max_candidates > 0) {
        *max_candidates = options->max_candidates > HWR_MAX_CANDIDATES
                              ? HWR_MAX_CANDIDATES : options->max_candidates;
    }
    return HWR_OK;
}

static void hwr_fill_template_stats(hwr_engine_t *engine) {
    size_t i;
    engine->template_count = (size_t)HWR_TEMPLATE_COUNT;
    engine->min_strokes = (size_t)HWR_TEMPLATES[0].stroke_count;
    engine->max_strokes = engine->min_strokes;
    engine->total_strokes = 0u;
    for (i = 0u; i < engine->template_count; ++i) {
        size_t strokes = (size_t)HWR_TEMPLATES[i].stroke_count;
        engine->total_strokes += strokes;
        if (strokes < engine->min_strokes) engine->min_strokes = strokes;
        if (strokes > engine->max_strokes) engine->max_strokes = strokes;
    }
}

hwr_engine_t *hwr_create(void) {
    hwr_engine_t *engine = NULL;
    if (hwr_create_ex(NULL, &engine) != HWR_OK) return NULL;
    return engine;
}

hwr_error_t hwr_create_ex(const hwr_config_t *config, hwr_engine_t **out_engine) {
    hwr_engine_t *engine;
    HwrBackend *backend = NULL;
    const char *model_path = NULL;
    const char *dict_path = NULL;
    const char *runtime_path = NULL;
    int threads = 0;
    hwr_error_t err;
    if (out_engine == NULL) return HWR_ERR_INVALID_ARGUMENT;
    *out_engine = NULL;
    if (config != NULL) {
        if (config->struct_size != 0u && config->struct_size != (uint32_t)sizeof(hwr_config_t)) return HWR_ERR_INVALID_ARGUMENT;
        if (config->intra_op_threads < 0) return HWR_ERR_INVALID_ARGUMENT;
        model_path = config->model_path;
        dict_path = config->dict_path;
        runtime_path = config->runtime_path;
        threads = config->intra_op_threads;
    }
    err = hwr_backend_create(model_path, dict_path, runtime_path, threads, &backend);
    if (err != HWR_OK) return err;
    engine = (hwr_engine_t *)calloc(1u, sizeof(*engine));
    if (engine == NULL) { hwr_backend_destroy(backend); return HWR_ERR_NO_MEMORY; }
    engine->backend = backend;
    hwr_fill_template_stats(engine);
    if (engine->template_count == 0u || engine->min_strokes == 0u || engine->max_strokes > HWR_MAX_STROKES) {
        hwr_destroy(engine);
        return HWR_ERR_INTERNAL;
    }
    *out_engine = engine;
    return HWR_OK;
}

void hwr_destroy(hwr_engine_t *engine) {
    if (engine == NULL) return;
    hwr_backend_destroy(engine->backend);
    free(engine);
}

hwr_error_t hwr_get_stats(const hwr_engine_t *engine, hwr_stats_t *out) {
    if (engine == NULL || out == NULL) return HWR_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    out->templates = engine->template_count;
    out->total_strokes = engine->total_strokes;
    out->min_strokes = engine->min_strokes;
    out->max_strokes = engine->max_strokes;
    return HWR_OK;
}

size_t hwr_template_count(const hwr_engine_t *engine) {
    return engine != NULL ? engine->template_count : 0u;
}

const char *hwr_template_text(const hwr_engine_t *engine, size_t index) {
    if (engine == NULL || index >= engine->template_count) return NULL;
    return HWR_TEMPLATES[index].text;
}

hwr_error_t hwr_template_strokes(const hwr_engine_t *engine, const char *text,
                                 hwr_point_t *out_points, size_t max_points,
                                 size_t *out_stroke_count) {
    size_t i, stroke, point;
    const HwrTemplateRecord *record = NULL;
    if (engine == NULL || text == NULL || out_stroke_count == NULL) return HWR_ERR_INVALID_ARGUMENT;
    for (i = 0u; i < engine->template_count; ++i) {
        if (strcmp(HWR_TEMPLATES[i].text, text) == 0) { record = &HWR_TEMPLATES[i]; break; }
    }
    if (record == NULL) return HWR_ERR_NOT_FOUND;
    *out_stroke_count = (size_t)record->stroke_count;
    if (out_points == NULL || max_points < (size_t)record->stroke_count * HWR_RESAMPLE_POINTS) {
        return HWR_ERR_BUFFER_TOO_SMALL;
    }
    {
        const unsigned char *p = HWR_TEMPLATE_POINTS + record->offset;
        for (stroke = 0u; stroke < (size_t)record->stroke_count; ++stroke) {
            for (point = 0u; point < HWR_RESAMPLE_POINTS; ++point) {
                out_points[stroke * HWR_RESAMPLE_POINTS + point].x = (float)p[0] / 255.0f;
                out_points[stroke * HWR_RESAMPLE_POINTS + point].y = (float)p[1] / 255.0f;
                p += 2;
            }
        }
    }
    return HWR_OK;
}

hwr_error_t hwr_recognize(const hwr_engine_t *engine, const hwr_stroke_t *strokes,
                          size_t stroke_count, const hwr_options_t *options,
                          hwr_candidates_t *out) {
    uint32_t flags = 0u;
    int max_candidates = HWR_DEFAULT_MAX_CANDIDATES;
    HwrAcceptContext context;
    hwr_candidate_t buffer[HWR_MAX_CANDIDATES];
    size_t count = 0u, i;
    hwr_error_t err;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (engine == NULL || strokes == NULL || out == NULL) return HWR_ERR_INVALID_ARGUMENT;
    err = hwr_parse_options(options, &flags, &max_candidates);
    if (err != HWR_OK) return err;
    if (stroke_count == 0u) return HWR_ERR_NO_STROKES;
    if (stroke_count > HWR_MAX_STROKES) return HWR_ERR_TOO_MANY_STROKES;
    if (engine->backend == NULL) return HWR_ERR_INTERNAL;
    context.exact_only = (flags & (uint32_t)HWR_QUERY_EXACT_STROKES_ONLY) != 0u ? 1 : 0;
    context.input_strokes = stroke_count;
    err = hwr_backend_recognize(engine->backend, strokes, stroke_count, (size_t)max_candidates,
                                hwr_accept_codepoint, &context, buffer, &count);
    if (err != HWR_OK) return err;
    if (count > 0u) {
        out->items = (hwr_candidate_t *)malloc(count * sizeof(*out->items));
        if (out->items == NULL) return HWR_ERR_NO_MEMORY;
        for (i = 0u; i < count; ++i) {
            uint32_t template_strokes = hwr_lookup_stroke_count(buffer[i].codepoint);
            buffer[i].stroke_count = template_strokes;
            buffer[i].matched_strokes = (uint32_t)stroke_count;
            buffer[i].complete = (template_strokes != 0u && (size_t)template_strokes == stroke_count) ? 1 : 0;
        }
        memcpy(out->items, buffer, count * sizeof(*out->items));
        out->count = count;
        out->capacity = count;
    }
    return HWR_OK;
}

void hwr_candidates_free(hwr_candidates_t *candidates) {
    if (candidates == NULL) return;
    free(candidates->items);
    memset(candidates, 0, sizeof(*candidates));
}
