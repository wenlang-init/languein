/* hwr 最小完整示例：用内置示例笔迹作为输入，交给 PP-OCRv6 后端识别，打印候选并释放。 */
#include "hwr.h"

#include <stdio.h>
#include <string.h>

int main(void) {
    hwr_engine_t *engine = hwr_create();
    hwr_stats_t stats;
    hwr_candidates_t out = {0};
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    size_t sc = 0u, s, i;
    static const char *const inputs[] = {"中", "国", "你", "好"};
    if (engine == NULL) { fprintf(stderr, "hwr_create failed\n"); return 1; }
    hwr_get_stats(engine, &stats);
    printf("hwr %s (PP-OCRv6 + ONNX Runtime): %zu sample templates, %zu strokes\n", hwr_version(), stats.templates, stats.total_strokes);

    for (i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        printf("--- input strokes of %s ---\n", inputs[i]);
        if (hwr_template_strokes(engine, inputs[i], pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) continue;
        for (s = 0; s < sc; ++s) { strokes[s].points = pts + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS; }
        if (hwr_recognize(engine, strokes, sc, NULL, &out) == HWR_OK) {
            for (s = 0; s < out.count && s < 5u; ++s) {
                printf("%2zu. %s  confidence=%.1f%%  distance=%.4f  input %u strokes, template %u strokes\n", s + 1u, out.items[s].text,
                       out.items[s].score * 100.0, out.items[s].distance, out.items[s].matched_strokes, out.items[s].stroke_count);
            }
            hwr_candidates_free(&out);
        }
    }
    printf("--- first 2 strokes of 中 (partial input: the model guesses from what is written so far) ---\n");
    if (hwr_template_strokes(engine, "中", pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) == HWR_OK) {
        for (s = 0; s < sc; ++s) { strokes[s].points = pts + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS; }
        if (hwr_recognize(engine, strokes, 2u, NULL, &out) == HWR_OK) {
            for (s = 0; s < out.count && s < 5u; ++s) printf("%2zu. %s (%u/%u)\n", s + 1u, out.items[s].text, out.items[s].matched_strokes, out.items[s].stroke_count);
            hwr_candidates_free(&out);
        }
    }
    hwr_destroy(engine);
    return 0;
}
