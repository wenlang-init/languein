/* t26 最小完整示例：全拼/简拼/混拼、补齐、纠错、上屏与上下文排序。 */
#include "t26.h"

#include <stdio.h>
#include <string.h>

static void show(const t26_candidates_t *out) {
    size_t i;
    for (i = 0; i < out->count; ++i) {
        printf("%2zu. %-12s %-22s %-16s %-9s %s%s\n", i + 1u, out->items[i].text,
               out->items[i].pinyin, out->items[i].keys, out->items[i].initials,
               t26_candidate_kind_name(out->items[i].kind),
               out->items[i].abbreviated ? " (abbr)" : "");
    }
}

static void run_query(t26_engine_t *engine, const char *input) {
    t26_query_options_t options;
    t26_candidates_t out = {0};
    t26_query_options_init(&options);
    options.max_candidates = 5;
    printf("--- %s ---\n", input);
    if (t26_query(engine, input, &options, &out) == T26_OK) {
        show(&out);
        t26_candidates_free(&out);
    }
}

int main(void) {
    t26_engine_t *engine = t26_create();
    t26_candidates_t out = {0};
    t26_stats_t stats;
    if (engine == NULL) {
        fprintf(stderr, "t26_create failed\n");
        return 1;
    }
    t26_get_stats(engine, &stats);
    printf("t26 %s: %zu entries, %zu forms\n", t26_version(), stats.entries, stats.forms);

    run_query(engine, "zhongguo");   /* 全拼 */
    run_query(engine, "zg");         /* 简拼 */
    run_query(engine, "zhongg");     /* 混拼 */
    run_query(engine, "zhonggu");    /* 补齐 */
    run_query(engine, "xi'an");      /* 音节边界 */
    run_query(engine, "zhonhguo");   /* 纠错 */

    printf("--- context: commit 你好 then query ma ---\n");
    t26_commit(engine, "你好");
    if (t26_query(engine, "ma", NULL, &out) == T26_OK) {
        show(&out);
        t26_candidates_free(&out);
    }
    printf("--- next-word prediction after 你好 ---\n");
    if (t26_predict(engine, &out) == T26_OK) {
        show(&out);
        t26_candidates_free(&out);
    }
    t26_destroy(engine);
    return 0;
}
