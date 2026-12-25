#include "hwr.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(condition) do { ++g_checks; if (!(condition)) { fprintf(stderr, "  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #condition); ++g_failures; } } while (0)
#define CHECK_INT(actual, expected) do { long long a_ = (long long)(actual), e_ = (long long)(expected); ++g_checks; if (a_ != e_) { fprintf(stderr, "  [FAIL] %s:%d: %s = %lld, expected %lld\n", __FILE__, __LINE__, #actual, a_, e_); ++g_failures; } } while (0)
#define CHECK_STR(actual, expected) do { const char *a_ = (actual), *e_ = (expected); ++g_checks; if (a_ == NULL || strcmp(a_, e_) != 0) { fprintf(stderr, "  [FAIL] %s:%d: %s = \"%s\", expected \"%s\"\n", __FILE__, __LINE__, #actual, a_ == NULL ? "(null)" : a_, e_); ++g_failures; } } while (0)

static hwr_engine_t *make_engine(void) {
    hwr_engine_t *engine = NULL;
    hwr_error_t err = hwr_create_ex(NULL, &engine);
    if (err != HWR_OK || engine == NULL) {
        fprintf(stderr, "  [FAIL] hwr_create_ex returned %d (%s)\n", (int)err, hwr_strerror(err));
        ++g_failures;
        return NULL;
    }
    return engine;
}

static unsigned long long g_rng = 0x9E3779B97F4A7C15ULL;
static double rnd_signed(double amplitude) {
    g_rng ^= g_rng << 13; g_rng ^= g_rng >> 7; g_rng ^= g_rng << 17;
    return ((double)(g_rng >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0) * amplitude;
}

static void make_strokes(hwr_point_t *points, hwr_stroke_t *strokes, size_t *stroke_count) {
    size_t s;
    for (s = 0; s < *stroke_count; ++s) {
        strokes[s].points = points + s * HWR_RESAMPLE_POINTS;
        strokes[s].point_count = HWR_RESAMPLE_POINTS;
    }
}

/* UTF-8 single-codepoint characters used by the accuracy smoke tests. */
static const char *const COMMON_CHARS[] = {
    "中", "国", "你", "好", "我", "是", "的", "人", "大", "小", "一", "二", "三", "十", "木", "手",
    "写", "输", "入", "法", "学", "习", "工", "作", "生", "活", "北", "京", "上", "海", "天", "气",
    "很", "开", "心", "明", "白", "朋", "友", "再", "见", "谢", "今", "日", "月", "水", "火", "山"
};

static void test_version_and_options(void) {
    hwr_options_t options;
    hwr_config_t config;
    hwr_engine_t *engine = (hwr_engine_t *)(uintptr_t)1;
    hwr_config_t bad;
    CHECK_STR(hwr_version(), "2.0.0");
    CHECK_STR(hwr_version(), HWR_VERSION_STRING);
    CHECK(strlen(hwr_strerror(HWR_ERR_NO_STROKES)) > 0u);
    CHECK(strlen(hwr_strerror(HWR_ERR_NOT_FOUND)) > 0u);
    CHECK(strlen(hwr_strerror(HWR_ERR_BACKEND)) > 0u);
    CHECK(strlen(hwr_strerror(HWR_ERR_MODEL)) > 0u);
    CHECK(strcmp(hwr_strerror(HWR_ERR_MODEL), hwr_strerror(HWR_ERR_BACKEND)) != 0);
    CHECK(strlen(hwr_strerror((hwr_error_t)-999)) > 0u);
    hwr_options_init(&options);
    CHECK_INT(options.struct_size, sizeof(options));
    CHECK_INT(options.flags, 0);
    CHECK_INT(options.max_candidates, HWR_DEFAULT_MAX_CANDIDATES);
    hwr_options_init(NULL);
    hwr_config_init(&config);
    CHECK_INT(config.struct_size, sizeof(config));
    CHECK(config.model_path == NULL && config.dict_path == NULL && config.runtime_path == NULL);
    CHECK_INT(config.intra_op_threads, 0);
    hwr_config_init(NULL);

    CHECK_INT(hwr_create_ex(NULL, NULL), HWR_ERR_INVALID_ARGUMENT);
    /* Default configuration finds onnxruntime.dll and the model next to the executable. */
    CHECK_INT(hwr_create_ex(&config, &engine), HWR_OK);
    CHECK(engine != NULL);
    hwr_destroy(engine);
    engine = (hwr_engine_t *)(uintptr_t)1;
    { hwr_engine_t *null_config_engine = NULL; CHECK_INT(hwr_create_ex(NULL, &null_config_engine), HWR_OK); CHECK(null_config_engine != NULL); hwr_destroy(null_config_engine); }
    hwr_config_init(&bad);
    bad.struct_size = 3u;
    CHECK_INT(hwr_create_ex(&bad, &engine), HWR_ERR_INVALID_ARGUMENT);
    CHECK(engine == NULL);
    hwr_config_init(&bad);
    bad.intra_op_threads = -1;
    CHECK_INT(hwr_create_ex(&bad, &engine), HWR_ERR_INVALID_ARGUMENT);
    CHECK(engine == NULL);
    hwr_config_init(&bad);
    bad.model_path = "Z:/hwr-no-such-dir/no-such-model.onnx";
    bad.dict_path = "Z:/hwr-no-such-dir/no-such-dict.txt";
    CHECK_INT(hwr_create_ex(&bad, &engine), HWR_ERR_MODEL);
    CHECK(engine == NULL);
    hwr_config_init(&bad);
    bad.dict_path = "Z:/hwr-no-such-dir/no-such-dict.txt";
    CHECK_INT(hwr_create_ex(&bad, &engine), HWR_ERR_MODEL);
    CHECK(engine == NULL);
}

static float average_y(const hwr_point_t *pts, size_t stroke) {
    float sum = 0.0f; size_t j;
    for (j = 0u; j < (size_t)HWR_RESAMPLE_POINTS; ++j) sum += pts[stroke * HWR_RESAMPLE_POINTS + j].y;
    return sum / (float)HWR_RESAMPLE_POINTS;
}

static void test_stats_and_templates(void) {
    hwr_engine_t *engine = make_engine();
    hwr_stats_t stats;
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    size_t sc = 0u, i;
    if (engine == NULL) return;
    CHECK_INT(hwr_get_stats(NULL, &stats), HWR_ERR_INVALID_ARGUMENT);
    CHECK_INT(hwr_get_stats(engine, NULL), HWR_ERR_INVALID_ARGUMENT);
    CHECK_INT(hwr_get_stats(engine, &stats), HWR_OK);
    CHECK_INT(stats.templates, 3500);
    CHECK_INT(stats.total_strokes, 33959);
    CHECK_INT(stats.min_strokes, 1);
    CHECK_INT(stats.max_strokes, 24);
    CHECK_INT(hwr_template_count(engine), 3500);
    CHECK_INT(hwr_template_count(NULL), 0);
    CHECK_STR(hwr_template_text(engine, 0), "一");
    CHECK(hwr_template_text(engine, 3500) == NULL);
    CHECK(hwr_template_text(NULL, 0) == NULL);
    CHECK_INT(hwr_template_strokes(engine, "中", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc), HWR_OK);
    CHECK_INT(sc, 4);
    for (i = 0; i < sc * HWR_RESAMPLE_POINTS; ++i) {
        CHECK(pts[i].x >= 0.0f && pts[i].x <= 1.0f);
        CHECK(pts[i].y >= 0.0f && pts[i].y <= 1.0f);
    }
    /* Regression for the old y-up bug: in 三 the three horizontal strokes go top -> bottom (y increasing). */
    CHECK_INT(hwr_template_strokes(engine, "三", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc), HWR_OK);
    CHECK_INT(sc, 3);
    CHECK(average_y(pts, 0u) < average_y(pts, 1u) && average_y(pts, 1u) < average_y(pts, 2u));
    /* In 人 the first stroke starts near the top (small y) and ends lower down: regression for the y-up bug. */
    CHECK_INT(hwr_template_strokes(engine, "人", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc), HWR_OK);
    CHECK_INT(sc, 2);
    CHECK(pts[0].y < 0.2f);
    CHECK(pts[HWR_RESAMPLE_POINTS - 1u].y > 0.8f);
    sc = 0u;
    CHECK_INT(hwr_template_strokes(engine, "中", NULL, 0u, &sc), HWR_ERR_BUFFER_TOO_SMALL);
    CHECK_INT(sc, 4);
    sc = 0u;
    CHECK_INT(hwr_template_strokes(engine, "中", pts, 10u, &sc), HWR_ERR_BUFFER_TOO_SMALL);
    CHECK_INT(sc, 4);
    CHECK_INT(hwr_template_strokes(engine, "龘", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc), HWR_ERR_NOT_FOUND);
    CHECK_INT(hwr_template_strokes(engine, "A", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc), HWR_ERR_NOT_FOUND);
    CHECK_INT(hwr_template_strokes(NULL, "中", pts, 384u, &sc), HWR_ERR_INVALID_ARGUMENT);
    CHECK_INT(hwr_template_strokes(engine, NULL, pts, 384u, &sc), HWR_ERR_INVALID_ARGUMENT);
    CHECK_INT(hwr_template_strokes(engine, "中", pts, 384u, NULL), HWR_ERR_INVALID_ARGUMENT);
    hwr_destroy(engine);
}

static void test_input_validation(void) {
    hwr_engine_t *engine = make_engine();
    hwr_candidates_t out;
    hwr_point_t point = {1.0f, 2.0f};
    hwr_point_t many[HWR_MAX_STROKE_POINTS + 1u];
    hwr_stroke_t stroke = {&point, 1u};
    hwr_stroke_t strokes[HWR_MAX_STROKES + 1u];
    hwr_options_t options;
    size_t i;
    if (engine == NULL) return;
    for (i = 0; i < HWR_MAX_STROKES + 1u; ++i) strokes[i] = stroke;
    for (i = 0; i < HWR_MAX_STROKE_POINTS + 1u; ++i) { many[i].x = (float)i; many[i].y = 1.0f; }

    out.items = (hwr_candidate_t *)(uintptr_t)1; out.count = 99u; out.capacity = 99u;
    CHECK_INT(hwr_recognize(engine, &stroke, 0u, NULL, &out), HWR_ERR_NO_STROKES);
    CHECK(out.items == NULL && out.count == 0u);
    CHECK_INT(hwr_recognize(engine, strokes, HWR_MAX_STROKES + 1u, NULL, &out), HWR_ERR_TOO_MANY_STROKES);
    CHECK(out.items == NULL && out.count == 0u);
    CHECK_INT(hwr_recognize(engine, NULL, 1u, NULL, &out), HWR_ERR_INVALID_ARGUMENT);
    CHECK_INT(hwr_recognize(NULL, &stroke, 1u, NULL, &out), HWR_ERR_INVALID_ARGUMENT);
    CHECK_INT(hwr_recognize(engine, &stroke, 1u, NULL, NULL), HWR_ERR_INVALID_ARGUMENT);
    {
        hwr_stroke_t bad = {NULL, 1u};
        CHECK_INT(hwr_recognize(engine, &bad, 1u, NULL, &out), HWR_ERR_INVALID_STROKE);
        bad.points = &point; bad.point_count = 0u;
        CHECK_INT(hwr_recognize(engine, &bad, 1u, NULL, &out), HWR_ERR_INVALID_STROKE);
        bad.point_count = HWR_MAX_STROKE_POINTS + 1u; bad.points = many;
        CHECK_INT(hwr_recognize(engine, &bad, 1u, NULL, &out), HWR_ERR_INVALID_STROKE);
    }
    {
        hwr_point_t nan_point = {0.0f, 0.0f};
        hwr_stroke_t bad = {&nan_point, 1u};
        nan_point.x = (float)NAN;
        CHECK_INT(hwr_recognize(engine, &bad, 1u, NULL, &out), HWR_ERR_INVALID_STROKE);
        nan_point.x = (float)INFINITY;
        CHECK_INT(hwr_recognize(engine, &bad, 1u, NULL, &out), HWR_ERR_INVALID_STROKE);
    }
    hwr_options_init(&options);
    options.struct_size = 3u;
    CHECK_INT(hwr_recognize(engine, &stroke, 1u, &options, &out), HWR_ERR_INVALID_ARGUMENT);
    CHECK(out.items == NULL && out.count == 0u);
    hwr_options_init(&options);
    options.flags = 0x80000000u;
    CHECK_INT(hwr_recognize(engine, &stroke, 1u, &options, &out), HWR_ERR_INVALID_ARGUMENT);
    hwr_options_init(&options);
    options.max_candidates = 3;
    CHECK_INT(hwr_recognize(engine, &stroke, 1u, &options, &out), HWR_OK);
    CHECK_INT(out.count, 3);
    hwr_candidates_free(&out);
    hwr_options_init(&options);
    options.max_candidates = 1000;
    CHECK_INT(hwr_recognize(engine, &stroke, 1u, &options, &out), HWR_OK);
    CHECK_INT(out.count, HWR_MAX_CANDIDATES);
    hwr_candidates_free(&out);
    hwr_options_init(&options);
    options.max_candidates = 0;
    CHECK_INT(hwr_recognize(engine, &stroke, 1u, &options, &out), HWR_OK);
    CHECK_INT(out.count, HWR_DEFAULT_MAX_CANDIDATES);
    hwr_candidates_free(&out);
    {
        hwr_options_t zeroed;
        memset(&zeroed, 0, sizeof(zeroed));
        CHECK_INT(hwr_recognize(engine, &stroke, 1u, &zeroed, &out), HWR_OK);
        CHECK_INT(out.count, HWR_DEFAULT_MAX_CANDIDATES);
        hwr_candidates_free(&out);
    }
    /* Degenerate input: a single point, and 24 identical one-point strokes. */
    CHECK_INT(hwr_recognize(engine, &stroke, 1u, NULL, &out), HWR_OK);
    CHECK(out.count > 0u);
    hwr_candidates_free(&out);
    CHECK_INT(hwr_recognize(engine, strokes, HWR_MAX_STROKES, NULL, &out), HWR_OK);
    CHECK(out.count > 0u);
    hwr_candidates_free(&out);
    out.items = NULL; out.count = 0u; out.capacity = 0u;
    hwr_candidates_free(&out);
    hwr_candidates_free(&out);
    hwr_candidates_free(NULL);
    hwr_destroy(NULL);
    hwr_destroy(engine);
}

/* Verify candidate invariants shared by every neural result. */
static void check_candidate_invariants(const hwr_candidates_t *out, size_t expected_strokes, int max_candidates) {
    size_t i, j;
    CHECK(out->count <= (size_t)max_candidates);
    for (i = 0; i < out->count; ++i) {
        const hwr_candidate_t *c = &out->items[i];
        CHECK(c->score >= 0.0 && c->score <= 1.0);
        CHECK(fabs(c->distance - (1.0 - c->score)) < 1e-12);
        CHECK(c->codepoint >= 0x3400u && c->codepoint <= 0x9FFFu);
        CHECK(c->text[0] != '\0');
        CHECK_INT(c->matched_strokes, expected_strokes);
        CHECK_INT(c->complete, c->stroke_count != 0u && (size_t)c->stroke_count == expected_strokes);
        if (i > 0u) CHECK(out->items[i - 1u].score >= c->score);
        for (j = 0; j < i; ++j) CHECK(strcmp(out->items[j].text, c->text) != 0);
    }
}

static void test_exact_recognition_all_templates(void) {
    hwr_engine_t *engine = make_engine();
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    size_t i, total, sc;
    int top1 = 0, top5 = 0, complete = 0, bad_contract = 0;
    double worst = 0.0;
    if (engine == NULL) return;
    total = hwr_template_count(engine);
    for (i = 0; i < total; ++i) {
        const char *ch = hwr_template_text(engine, i);
        hwr_candidates_t out = {NULL, 0u, 0u};
        hwr_options_t options;
        size_t j; int found = 0;
        hwr_options_init(&options); options.max_candidates = 5;
        sc = 0u;
        if (hwr_template_strokes(engine, ch, pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) { ++g_failures; continue; }
        make_strokes(pts, strokes, &sc);
        if (hwr_recognize(engine, strokes, sc, &options, &out) != HWR_OK || out.count == 0u) { ++g_failures; hwr_candidates_free(&out); continue; }
        for (j = 0; j < out.count; ++j) {
            if (strcmp(out.items[j].text, ch) == 0) {
                if (j == 0u) ++top1;
                ++found;
            }
        }
        if (found > 0) ++top5;
        {
            const hwr_candidate_t *top = &out.items[0];
            if (top->complete == 1 && top->stroke_count == sc && top->matched_strokes == sc &&
                top->codepoint >= 0x4E00u && top->score > 0.0) ++complete;
            if (top->distance > worst) worst = top->distance;
            for (j = 0; j < out.count; ++j) {
                const hwr_candidate_t *c = &out.items[j];
                if (c->matched_strokes != sc || c->distance < 0.0 || c->score < 0.0) ++bad_contract;
            }
        }
        hwr_candidates_free(&out);
    }
    printf("  exact-template top1=%d/%zu, top5=%d/%zu, max distance(of top1)=%.4f\n", top1, total, top5, total, worst);
    CHECK_INT(total, 3500);
    /* Measured on this build: 3448/3500 top1. Thresholds allow small renderer tuning; regressions stay visible. */
    CHECK(top1 >= 3400);
    CHECK(top5 >= 3495);
    CHECK(complete >= top1 && complete <= (int)total); /* every correct top1 has matching template strokes; some look-alike misses do too */
    CHECK_INT(bad_contract, 0);
    hwr_destroy(engine);
}

static void append_text(char *buf, size_t cap, const char *text) {
    size_t used = strlen(buf), add = strlen(text);
    if (used + add + 1u <= cap) { memcpy(buf + used, text, add + 1u); }
}

static void test_jitter_invariance(void) {
    hwr_engine_t *engine = make_engine();
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_point_t work[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    size_t i;
    int exact_top1 = 0, jitter_top1 = 0, sparse_top5 = 0, affine_top1 = 0;
    size_t n = sizeof(COMMON_CHARS) / sizeof(COMMON_CHARS[0]);
    size_t miss_exact = 0u, miss_jitter = 0u, miss_affine = 0u, miss_sparse = 0u;
    char exact_misses[256] = {0}, jitter_misses[256] = {0}, affine_misses[256] = {0}, sparse_misses[256] = {0};
    if (engine == NULL) return;
    for (i = 0; i < n; ++i) {
        const char *ch = COMMON_CHARS[i];
        hwr_candidates_t out = {NULL, 0u, 0u};
        size_t sc = 0u, s, j;
        double angle = 0.05, ca = cos(angle), sa = sin(angle);
        hwr_options_t options;
        hwr_options_init(&options);
        options.max_candidates = 5;
        if (hwr_template_strokes(engine, ch, pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) { ++g_failures; continue; }

        /* 1. exact template (upright) */
        make_strokes(pts, strokes, &sc);
        CHECK_INT(hwr_recognize(engine, strokes, sc, &options, &out), HWR_OK);
        if (out.count > 0u && strcmp(out.items[0].text, ch) == 0) ++exact_top1;
        else if (miss_exact < 10u) { append_text(exact_misses, sizeof(exact_misses), ch); append_text(exact_misses, sizeof(exact_misses), ">"); if (out.count > 0u) append_text(exact_misses, sizeof(exact_misses), out.items[0].text); append_text(exact_misses, sizeof(exact_misses), " "); ++miss_exact; }
        hwr_candidates_free(&out);

        /* 2. jitter + rotation/scale/translation: coordinates in pixels */
        for (s = 0; s < sc; ++s) {
            for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) {
                double x = pts[s * HWR_RESAMPLE_POINTS + j].x * 300.0 + 150.0 + rnd_signed(6.0);
                double y = pts[s * HWR_RESAMPLE_POINTS + j].y * 300.0 + 150.0 + rnd_signed(6.0);
                double rx = (x - 300.0) * ca - (y - 300.0) * sa, ry = (x - 300.0) * sa + (y - 300.0) * ca;
                work[s * HWR_RESAMPLE_POINTS + j].x = (float)(rx * 1.07 + 300.0 + 45.0);
                work[s * HWR_RESAMPLE_POINTS + j].y = (float)(ry * 1.07 + 300.0 - 30.0);
            }
            strokes[s].points = work + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS;
        }
        CHECK_INT(hwr_recognize(engine, strokes, sc, &options, &out), HWR_OK);
        check_candidate_invariants(&out, sc, 5);
        if (out.count > 0u && strcmp(out.items[0].text, ch) == 0) ++jitter_top1;
        else if (miss_jitter < 10u) { append_text(jitter_misses, sizeof(jitter_misses), ch); append_text(jitter_misses, sizeof(jitter_misses), ">"); if (out.count > 0u) append_text(jitter_misses, sizeof(jitter_misses), out.items[0].text); append_text(jitter_misses, sizeof(jitter_misses), " "); ++miss_jitter; }
        hwr_candidates_free(&out);

        /* 3. pure affine (translation/scale only) */
        for (s = 0; s < sc; ++s) {
            for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) {
                work[s * HWR_RESAMPLE_POINTS + j].x = pts[s * HWR_RESAMPLE_POINTS + j].x * 432.0f - 120.0f;
                work[s * HWR_RESAMPLE_POINTS + j].y = pts[s * HWR_RESAMPLE_POINTS + j].y * 432.0f + 77.0f;
            }
            strokes[s].points = work + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS;
        }
        CHECK_INT(hwr_recognize(engine, strokes, sc, &options, &out), HWR_OK);
        if (out.count > 0u && strcmp(out.items[0].text, ch) == 0) ++affine_top1;
        else if (miss_affine < 10u) { append_text(affine_misses, sizeof(affine_misses), ch); append_text(affine_misses, sizeof(affine_misses), ">"); if (out.count > 0u) append_text(affine_misses, sizeof(affine_misses), out.items[0].text); append_text(affine_misses, sizeof(affine_misses), " "); ++miss_affine; }
        hwr_candidates_free(&out);

        /* 4. sparse user sampling: 4 points per stroke with noise */
        for (s = 0; s < sc; ++s) {
            for (j = 0; j < 4u; ++j) {
                work[s * 4u + j].x = pts[s * HWR_RESAMPLE_POINTS + j * 4u].x * 300.0f + (float)rnd_signed(4.0);
                work[s * 4u + j].y = pts[s * HWR_RESAMPLE_POINTS + j * 4u].y * 300.0f + (float)rnd_signed(4.0);
            }
            strokes[s].points = work + s * 4u; strokes[s].point_count = 4u;
        }
        CHECK_INT(hwr_recognize(engine, strokes, sc, &options, &out), HWR_OK);
        check_candidate_invariants(&out, sc, 5);
        {
            int in_top5 = 0;
            for (j = 0; j < out.count && j < 5u; ++j) if (strcmp(out.items[j].text, ch) == 0) { in_top5 = 1; ++sparse_top5; break; }
            if (!in_top5 && miss_sparse < 10u) { append_text(sparse_misses, sizeof(sparse_misses), ch); append_text(sparse_misses, sizeof(sparse_misses), " "); ++miss_sparse; }
        }
        hwr_candidates_free(&out);
    }
    printf("  common[%zu]: exact top1=%d, jitter+affine top1=%d, pure affine top1=%d, sparse(4pts)+noise top5=%d\n",
           n, exact_top1, jitter_top1, affine_top1, sparse_top5);
    if (miss_exact != 0u) printf("    exact misses : %s\n", exact_misses);
    if (miss_jitter != 0u) printf("    jitter misses: %s\n", jitter_misses);
    if (miss_affine != 0u) printf("    affine misses: %s\n", affine_misses);
    if (miss_sparse != 0u) printf("    sparse misses: %s\n", sparse_misses);
    /* Measured on this build: exact 46/48, jitter 47/48, affine 46/48, sparse top5 48/48. */
    CHECK(exact_top1 >= 46);
    CHECK(jitter_top1 >= 46);
    CHECK(affine_top1 >= 45);
    CHECK_INT(sparse_top5, (int)n);
    hwr_destroy(engine);
}

static void test_partial_and_ordering(void) {
    hwr_engine_t *engine = make_engine();
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    hwr_candidates_t out = {NULL, 0u, 0u};
    hwr_options_t options;
    size_t sc = 0u, i;
    if (engine == NULL) return;
    CHECK_INT(hwr_template_strokes(engine, "中", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc), HWR_OK);
    make_strokes(pts, strokes, &sc);

    hwr_options_init(&options); options.max_candidates = 10;
    CHECK_INT(hwr_recognize(engine, strokes, 1u, &options, &out), HWR_OK);
    CHECK(out.count > 0u && out.count <= 10u);
    check_candidate_invariants(&out, 1u, 10);
    hwr_candidates_free(&out);

    CHECK_INT(hwr_recognize(engine, strokes, 2u, &options, &out), HWR_OK);
    CHECK(out.count > 0u);
    check_candidate_invariants(&out, 2u, 10);
    CHECK_STR(out.items[0].text, "口"); /* the first 2 strokes of 中 look like 口's top/left sides */
    CHECK(out.items[0].stroke_count == 3u && out.items[0].complete == 0);
    hwr_candidates_free(&out);

    /* exact-only keeps only candidates whose template stroke count equals the 2 input strokes. */
    hwr_options_init(&options); options.max_candidates = 32; options.flags = HWR_QUERY_EXACT_STROKES_ONLY;
    CHECK_INT(hwr_recognize(engine, strokes, 2u, &options, &out), HWR_OK);
    CHECK(out.count > 0u);
    for (i = 0; i < out.count; ++i) {
        CHECK_INT(out.items[i].complete, 1);
        CHECK_INT(out.items[i].stroke_count, 2);
        CHECK_INT(out.items[i].matched_strokes, 2);
        if (i > 0u) CHECK(out.items[i - 1u].score >= out.items[i].score);
    }
    CHECK_INT(out.count, 19); /* the template library has 19 two-stroke characters */
    hwr_candidates_free(&out);

    /* full 中 with exact-only: top1 is 中 and only 4-stroke-template characters appear. */
    hwr_options_init(&options); options.max_candidates = 32; options.flags = HWR_QUERY_EXACT_STROKES_ONLY;
    CHECK_INT(hwr_recognize(engine, strokes, sc, &options, &out), HWR_OK);
    CHECK(out.count > 0u);
    for (i = 0; i < out.count; ++i) { CHECK_INT(out.items[i].complete, 1); CHECK_INT(out.items[i].stroke_count, sc); }
    CHECK_STR(out.items[0].text, "中");
    CHECK(out.items[0].score > 0.9);
    hwr_candidates_free(&out);

    /* Stroke-order independence: reverse the stroke order of 国 and it is still recognized. */
    {
        hwr_point_t rev_pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
        size_t gsc = 0u, s, j;
        CHECK_INT(hwr_template_strokes(engine, "国", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &gsc), HWR_OK);
        for (s = 0; s < gsc; ++s) {
            for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) {
                rev_pts[(gsc - 1u - s) * HWR_RESAMPLE_POINTS + (HWR_RESAMPLE_POINTS - 1u - j)] = pts[s * HWR_RESAMPLE_POINTS + j];
            }
            strokes[gsc - 1u - s].points = rev_pts + (gsc - 1u - s) * HWR_RESAMPLE_POINTS;
            strokes[gsc - 1u - s].point_count = HWR_RESAMPLE_POINTS;
        }
        hwr_options_init(&options); options.max_candidates = 5;
        CHECK_INT(hwr_recognize(engine, strokes, gsc, &options, &out), HWR_OK);
        CHECK(out.count > 0u);
        CHECK_STR(out.items[0].text, "国");
        hwr_candidates_free(&out);
        CHECK_INT(hwr_template_strokes(engine, "国", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &gsc), HWR_OK);
        make_strokes(pts, strokes, &gsc);
    }

    /* empty candidate list is allowed for a single click with non-CJK output filtered out */
    {
        hwr_point_t dot = {42.0f, -7.0f};
        hwr_stroke_t dot_stroke = {&dot, 1u};
        CHECK_INT(hwr_recognize(engine, &dot_stroke, 1u, NULL, &out), HWR_OK);
        CHECK(out.count > 0u);
        hwr_candidates_free(&out);
    }
    hwr_destroy(engine);
}

static void test_max_strokes_template(void) {
    hwr_engine_t *engine = make_engine();
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    hwr_candidates_t out = {NULL, 0u, 0u};
    size_t count = 0u, sc = 0u;
    const char *ch;
    if (engine == NULL) return;
    count = hwr_template_count(engine);
    ch = hwr_template_text(engine, count - 1u);
    CHECK_INT(hwr_template_strokes(engine, ch, pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc), HWR_OK);
    CHECK_INT(sc, 24);
    make_strokes(pts, strokes, &sc);
    CHECK_INT(hwr_recognize(engine, strokes, sc, NULL, &out), HWR_OK);
    CHECK(out.count > 0u);
    CHECK_STR(out.items[0].text, ch);
    CHECK_INT(out.items[0].complete, 1);
    CHECK_INT(out.items[0].stroke_count, 24);
    hwr_candidates_free(&out);
    /* 24 one-point strokes still works (no crash, valid results). */
    {
        hwr_point_t dots[HWR_MAX_STROKES];
        size_t i;
        for (i = 0; i < HWR_MAX_STROKES; ++i) { dots[i].x = 10.0f + (float)i; dots[i].y = 30.0f - (float)i; strokes[i].points = &dots[i]; strokes[i].point_count = 1u; }
        CHECK_INT(hwr_recognize(engine, strokes, HWR_MAX_STROKES, NULL, &out), HWR_OK);
        CHECK(out.count > 0u);
        hwr_candidates_free(&out);
    }
    hwr_destroy(engine);
}

static void run_test(const char *name, void (*fn)(void)) {
    int before_failures = g_failures, before_checks = g_checks;
    fn();
    printf("%-42s %s (%d checks)\n", name, g_failures == before_failures ? "PASS" : "FAIL", g_checks - before_checks);
    fflush(stdout);
}

int main(void) {
    printf("hwr %s — UCRT64 C11 unit tests (PP-OCRv6 + ONNX Runtime backend)\n", hwr_version());
    run_test("version_and_options", test_version_and_options);
    run_test("stats_and_templates", test_stats_and_templates);
    run_test("input_validation", test_input_validation);
    run_test("exact_recognition_all_templates", test_exact_recognition_all_templates);
    run_test("jitter_invariance", test_jitter_invariance);
    run_test("partial_and_ordering", test_partial_and_ordering);
    run_test("max_strokes_template", test_max_strokes_template);
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
