/* pinyin9 最小完整示例：查询、释放、上屏、上下文排序。 */
#include "pinyin9.h"

#include <stdio.h>
#include <string.h>

static void show(const pinyin9_candidates_t *out) {
    size_t i;
    for (i = 0; i < out->count; ++i) {
        printf("%2zu. %-14s %-12s %-11s %s\n", i + 1u, out->items[i].text,
               out->items[i].pinyin, out->items[i].digits,
               pinyin9_candidate_kind_name(out->items[i].kind));
    }
}

int main(void) {
    pinyin9_t *engine = pinyin9_create();
    pinyin9_candidates_t out = {0};
    pinyin9_query_options_t options;
    if (engine == NULL) {
        fprintf(stderr, "pinyin9_create failed\n");
        return 1;
    }
    pinyin9_query_options_init(&options);
    options.max_candidates = 6;

    printf("--- 9466 completion ---\n");
    if (pinyin9_query(engine, "9466", &options, &out) == PY9_OK) {
        show(&out);
        pinyin9_candidates_free(&out);
    }

    printf("--- 64427 fuzzy ---\n");
    if (pinyin9_query(engine, "64427", &options, &out) == PY9_OK) {
        show(&out);
        if (out.count > 0u) {
            char chosen[PY9_TEXT_CAP];
            memcpy(chosen, out.items[0].text, strlen(out.items[0].text) + 1u);
            pinyin9_candidates_free(&out);
            pinyin9_commit(engine, chosen);
        } else {
            pinyin9_candidates_free(&out);
        }
    } else {
        pinyin9_candidates_free(&out);
    }

    printf("--- after 你好: 62 ---\n");
    if (pinyin9_query(engine, "62", &options, &out) == PY9_OK) {
        show(&out);
        pinyin9_candidates_free(&out);
    }
    pinyin9_destroy(engine);
    return 0;
}
