#include "hwr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static volatile uint64_t g_sink = 0u;

static double now_seconds(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void bench_char(hwr_engine_t *engine, const char *label, const char *ch, int max_queries, double min_seconds) {
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    size_t sc = 0u, s;
    int iterations = 0, count = 0;
    double start, elapsed;
    uint64_t sink = 0u;
    if (hwr_template_strokes(engine, ch, pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) {
        fprintf(stderr, "template missing for %s\n", ch); exit(1);
    }
    for (s = 0; s < sc; ++s) { strokes[s].points = pts + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS; }
    start = now_seconds();
    do {
        hwr_candidates_t out = {NULL, 0u, 0u};
        if (hwr_recognize(engine, strokes, sc, NULL, &out) != HWR_OK) { fprintf(stderr, "recognize failed\n"); exit(1); }
        sink += (uint64_t)out.count;
        if (out.count > 0u) sink += (unsigned char)out.items[0].text[0];
        count = (int)out.count;
        hwr_candidates_free(&out);
        ++iterations;
        elapsed = now_seconds() - start;
    } while (iterations < max_queries && elapsed < min_seconds);
    g_sink += sink;
    printf("%-28s %9.3f ms/query  (%4d queries, %.3f s, %d candidates)\n", label, elapsed * 1000.0 / (double)iterations, iterations, elapsed, count);
}

int main(void) {
    hwr_engine_t *engine;
    hwr_stats_t stats;
    double elapsed = 0.0;
    int i, runs = 5;
    printf("hwr %s benchmark — PP-OCRv6 small on ONNX Runtime CPU (results vary by machine)\n", hwr_version());
    for (i = 0; i < runs; ++i) {
        double start = now_seconds();
        hwr_engine_t *temp = hwr_create();
        if (temp == NULL) { fprintf(stderr, "hwr_create failed\n"); return 1; }
        elapsed += now_seconds() - start;
        hwr_destroy(temp);
    }
    printf("create+load ONNX Runtime session and PP-OCRv6 model+destroy: %.3f ms average over %d runs\n", elapsed * 1000.0 / (double)runs, runs);
    engine = hwr_create();
    if (engine == NULL) return 1;
    hwr_get_stats(engine, &stats);
    printf("sample templates: %zu characters, %zu strokes, min=%zu max=%zu\n\n", stats.templates, stats.total_strokes, stats.min_strokes, stats.max_strokes);
    bench_char(engine, "一 (1 stroke)", "一", 500, 0.20);
    bench_char(engine, "二 (2 strokes)", "二", 500, 0.20);
    bench_char(engine, "中 (4 strokes)", "中", 300, 0.20);
    bench_char(engine, "国 (8 strokes)", "国", 200, 0.20);
    bench_char(engine, "道 (12 strokes)", "道", 150, 0.20);
    bench_char(engine, "警 (19 strokes)", "警", 100, 0.20);
    bench_char(engine, "last template (24 strokes)", hwr_template_text(engine, hwr_template_count(engine) - 1u), 100, 0.20);
    printf("\nchecksum: %llu\n", (unsigned long long)g_sink);
    hwr_destroy(engine);
    return 0;
}
