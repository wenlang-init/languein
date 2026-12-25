#include "t26.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(condition) do { \
    ++g_checks; \
    if (!(condition)) { \
        fprintf(stderr, "  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++g_failures; \
    } \
} while (0)

#define CHECK_INT(actual, expected) do { \
    long long a_ = (long long)(actual); \
    long long e_ = (long long)(expected); \
    ++g_checks; \
    if (a_ != e_) { \
        fprintf(stderr, "  [FAIL] %s:%d: %s = %lld, expected %lld\n", __FILE__, __LINE__, #actual, a_, e_); \
        ++g_failures; \
    } \
} while (0)

#define CHECK_STR(actual, expected) do { \
    const char *a_ = (actual); \
    const char *e_ = (expected); \
    ++g_checks; \
    if (a_ == NULL || strcmp(a_, e_) != 0) { \
        fprintf(stderr, "  [FAIL] %s:%d: %s = \"%s\", expected \"%s\"\n", \
                __FILE__, __LINE__, #actual, a_ == NULL ? "(null)" : a_, e_); \
        ++g_failures; \
    } \
} while (0)

static const t26_candidate_t *find_text(const t26_candidates_t *out, const char *text) {
    size_t i;
    for (i = 0; i < out->count; ++i) {
        if (strcmp(out->items[i].text, text) == 0) return &out->items[i];
    }
    return NULL;
}

static int count_kind(const t26_candidates_t *out, t26_candidate_kind_t kind) {
    size_t i;
    int count = 0;
    for (i = 0; i < out->count; ++i) if (out->items[i].kind == kind) ++count;
    return count;
}

static int edit_distance_at_most_one(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b), i = 0, j = 0;
    int edits = 0;
    if (la > lb + 1u || lb > la + 1u) return 0;
    while (i < la && j < lb) {
        if (a[i] == b[j]) { ++i; ++j; continue; }
        if (++edits > 1) return 0;
        if (la > lb) ++i;
        else if (lb > la) ++j;
        else { ++i; ++j; }
    }
    if (i < la || j < lb) ++edits;
    return edits <= 1;
}

static t26_engine_t *make_engine(void) {
    t26_engine_t *engine = t26_create();
    if (engine == NULL) { fprintf(stderr, "  [FAIL] t26_create returned NULL\n"); ++g_failures; }
    return engine;
}

static void test_version_and_options(void) {
    t26_query_options_t options;
    CHECK_STR(t26_version(), T26_VERSION_STRING);
    CHECK_STR(t26_candidate_kind_name(T26_CAND_COMPLETION), "completion");
    CHECK_STR(t26_candidate_kind_name(T26_CAND_FUZZY), "fuzzy");
    CHECK(strlen(t26_strerror(T26_ERR_INVALID_LETTER)) > 0u);
    t26_query_options_init(&options);
    CHECK_INT(options.struct_size, sizeof(options));
    CHECK_INT(options.flags, 0);
    CHECK_INT(options.max_candidates, 20);
    CHECK_INT(options.beam_width, 24);
    CHECK_INT(options.fuzzy_min_exact, 6);
    t26_query_options_init(NULL);
}

static void test_input_validation(void) {
    t26_engine_t *engine = make_engine();
    t26_candidates_t out;
    char long_input[80];
    size_t i;
    if (engine == NULL) return;
    out.items = (t26_candidate_t *)(uintptr_t)1;
    out.count = 99u;
    CHECK_INT(t26_query(engine, "zhong1", NULL, &out), T26_ERR_INVALID_LETTER);
    CHECK(out.items == NULL && out.count == 0u);
    CHECK_INT(t26_query(engine, "zhong_guo", NULL, &out), T26_ERR_INVALID_LETTER);
    CHECK_INT(t26_query(engine, "zhong-guo", NULL, &out), T26_ERR_INVALID_LETTER);
    CHECK_INT(t26_query(engine, "zhongguo!", NULL, &out), T26_ERR_INVALID_LETTER);
    CHECK_INT(t26_query(engine, "ZHONGGUO", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zhong guo", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    t26_candidates_free(&out);
    for (i = 0; i < 65u; ++i) long_input[i] = 'a';
    long_input[65] = '\0';
    CHECK_INT(t26_query(engine, long_input, NULL, &out), T26_ERR_INPUT_TOO_LONG);
    CHECK(out.items == NULL && out.count == 0u);
    long_input[64] = '\0';
    CHECK_INT(t26_query(engine, long_input, NULL, &out), T26_OK);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(NULL, "nihao", NULL, &out), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_query(engine, NULL, NULL, &out), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_query(engine, "nihao", NULL, NULL), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_query(engine, "  ' ", NULL, &out), T26_OK);
    CHECK(out.count > 0u && out.items[0].kind == T26_CAND_PREDICTION);
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_full_pinyin(void) {
    t26_engine_t *engine = make_engine();
    t26_candidates_t out = {NULL, 0u, 0u};
    const t26_candidate_t *c;
    size_t i;
    if (engine == NULL) return;
    CHECK_INT(t26_query(engine, "zhongguo", NULL, &out), T26_OK);
    CHECK(out.count >= 1u);
    c = &out.items[0];
    CHECK_STR(c->text, "中国");
    CHECK_INT(c->kind, T26_CAND_EXACT);
    CHECK_STR(c->pinyin, "zhong guo");
    CHECK_STR(c->keys, "zhongguo");
    CHECK_STR(c->initials, "zg");
    CHECK_INT(c->abbreviated, 0);
    CHECK_INT(c->correction_distance, 0);
    for (i = 0; i < out.count; ++i) {
        CHECK(strlen(out.items[i].text) < T26_TEXT_CAP);
        CHECK(strlen(out.items[i].pinyin) < T26_PINYIN_CAP);
        CHECK(strlen(out.items[i].keys) < T26_KEYS_CAP);
        CHECK(strlen(out.items[i].initials) < T26_INITIALS_CAP);
        if (i > 0u) CHECK(out.items[i - 1u].score >= out.items[i].score - 1e-12);
        if (i > 0u) CHECK(strcmp(out.items[i - 1u].text, out.items[i].text) != 0);
    }
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "nihao", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_STR(out.items[0].keys, "nihao");
    CHECK_INT(out.items[0].abbreviated, 0);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "woaini", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "我爱你");
    CHECK_STR(out.items[0].pinyin, "wo ai ni");
    CHECK_STR(out.items[0].initials, "wan");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "jintiantianqihenhao", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "今天天气很好");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zhongguoren", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国人");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_INT(out.items[0].abbreviated, 0);
    t26_candidates_free(&out);
    /* 全拼完整词优先于同键序列的简拼解释。 */
    CHECK_INT(t26_query(engine, "wan", NULL, &out), T26_OK);
    CHECK_INT(out.items[0].abbreviated, 0);
    CHECK(strcmp(out.items[0].text, "我爱你") != 0);
    c = find_text(&out, "我爱你");
    if (c != NULL) CHECK_INT(c->abbreviated, 1);
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_abbreviation_and_mixed(void) {
    t26_engine_t *engine = make_engine();
    t26_candidates_t out = {NULL, 0u, 0u};
    if (engine == NULL) return;
    CHECK_INT(t26_query(engine, "zg", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_INT(out.items[0].abbreviated, 1);
    CHECK_STR(out.items[0].keys, "zg");
    CHECK_STR(out.items[0].initials, "zg");
    CHECK_STR(out.items[0].pinyin, "zhong guo");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "nh", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_INT(out.items[0].abbreviated, 1);
    CHECK_STR(out.items[0].keys, "nh");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zgr", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国人");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_INT(out.items[0].abbreviated, 1);
    CHECK_STR(out.items[0].keys, "zgr");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zguo", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_INT(out.items[0].abbreviated, 1);
    CHECK_STR(out.items[0].keys, "zguo");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zhongg", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_INT(out.items[0].abbreviated, 1);
    CHECK_STR(out.items[0].keys, "zhongg");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "wsm", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "为什么");
    CHECK_INT(out.items[0].abbreviated, 1);
    CHECK_STR(out.items[0].keys, "wsm");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "nhm", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好吗");
    CHECK_INT(out.items[0].abbreviated, 1);
    CHECK_STR(out.items[0].keys, "nhm");
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_completion(void) {
    t26_engine_t *engine = make_engine();
    t26_query_options_t options;
    t26_candidates_t out = {NULL, 0u, 0u};
    if (engine == NULL) return;
    CHECK_INT(t26_query(engine, "zhonggu", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_COMPLETION);
    CHECK_STR(out.items[0].keys, "zhongguo");
    CHECK_STR(out.items[0].initials, "zg");
    CHECK_INT(out.items[0].abbreviated, 0);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "niha", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好");
    CHECK_INT(out.items[0].kind, T26_CAND_COMPLETION);
    CHECK_STR(out.items[0].keys, "nihao");
    CHECK_INT(out.items[0].abbreviated, 0);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zho", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中");
    CHECK_INT(out.items[0].kind, T26_CAND_COMPLETION);
    CHECK_STR(out.items[0].keys, "zhong");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zgu", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_COMPLETION);
    CHECK_STR(out.items[0].keys, "zguo");
    CHECK_INT(out.items[0].abbreviated, 1);
    t26_candidates_free(&out);

    t26_query_options_init(&options);
    options.flags = (uint32_t)(T26_QUERY_NO_COMPLETION | T26_QUERY_NO_FUZZY);
    CHECK_INT(t26_query(engine, "zhonggu", &options, &out), T26_OK);
    CHECK_INT(count_kind(&out, T26_CAND_COMPLETION), 0);
    CHECK(find_text(&out, "中国") == NULL);
    CHECK(out.count > 0u);
    CHECK_STR(out.items[0].text, "中故");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zho", &options, &out), T26_OK);
    CHECK_INT(count_kind(&out, T26_CAND_COMPLETION), 0);
    CHECK_INT(count_kind(&out, T26_CAND_FUZZY), 0);
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_boundaries(void) {
    t26_engine_t *engine = make_engine();
    t26_query_options_t options;
    t26_candidates_t out = {NULL, 0u, 0u};
    const t26_candidate_t *c;
    if (engine == NULL) return;
    t26_query_options_init(&options);
    options.max_candidates = 64;
    CHECK_INT(t26_query(engine, "xi'an", &options, &out), T26_OK);
    CHECK_STR(out.items[0].text, "西安");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_STR(out.items[0].keys, "xian");
    CHECK_STR(out.items[0].initials, "xa");
    CHECK_INT(out.items[0].abbreviated, 0);
    CHECK(find_text(&out, "先") == NULL);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "xian", &options, &out), T26_OK);
    CHECK(find_text(&out, "先") != NULL);
    c = find_text(&out, "西安");
    CHECK(c != NULL);
    if (c != NULL) CHECK_INT(c->kind, T26_CAND_EXACT);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "xi'a", &options, &out), T26_OK);
    CHECK_STR(out.items[0].text, "西安");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK_STR(out.items[0].keys, "xia");
    CHECK_INT(out.items[0].abbreviated, 1);
    t26_candidates_free(&out);
    options.flags = (uint32_t)(T26_QUERY_NO_COMPLETION | T26_QUERY_NO_FUZZY);
    CHECK_INT(t26_query(engine, "zh'ongguo", &options, &out), T26_OK);
    CHECK(find_text(&out, "中国") == NULL);
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_fuzzy(void) {
    t26_engine_t *engine = make_engine();
    t26_query_options_t options;
    t26_candidates_t out = {NULL, 0u, 0u};
    size_t i;
    if (engine == NULL) return;
    t26_query_options_init(&options);
    options.max_candidates = 64;
    CHECK_INT(t26_query(engine, "zhonhguo", &options, &out), T26_OK);
    CHECK(out.count > 0u);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_FUZZY);
    CHECK_INT(out.items[0].correction_distance, 1);
    CHECK_STR(out.items[0].keys, "zhongguo");
    CHECK_INT(out.items[0].abbreviated, 0);
    for (i = 0; i < out.count; ++i) {
        if (out.items[i].kind == T26_CAND_FUZZY) {
            CHECK_INT(out.items[i].correction_distance, 1);
            CHECK(edit_distance_at_most_one("zhonhguo", out.items[i].keys));
        }
        if (i > 0u) CHECK(out.items[i - 1u].score >= out.items[i].score - 1e-12);
    }
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "nihap", &options, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好");
    CHECK_INT(out.items[0].kind, T26_CAND_FUZZY);
    CHECK_STR(out.items[0].keys, "nihao");
    CHECK(edit_distance_at_most_one("nihap", out.items[0].keys));
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zhonggup", &options, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_FUZZY);
    CHECK_STR(out.items[0].keys, "zhongguo");
    t26_candidates_free(&out);

    options.flags = (uint32_t)T26_QUERY_NO_FUZZY;
    CHECK_INT(t26_query(engine, "zhonhguo", &options, &out), T26_OK);
    CHECK_INT(count_kind(&out, T26_CAND_FUZZY), 0);
    CHECK(find_text(&out, "中国") == NULL);
    t26_candidates_free(&out);
    options.flags = (uint32_t)T26_QUERY_FORCE_FUZZY;
    CHECK_INT(t26_query(engine, "zhongguo", &options, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK(count_kind(&out, T26_CAND_FUZZY) > 0);
    for (i = 0; i < out.count; ++i) {
        if (out.items[i].kind == T26_CAND_FUZZY) {
            CHECK(edit_distance_at_most_one("zhongguo", out.items[i].keys));
            CHECK(strcmp(out.items[i].text, "中国") != 0);
        }
    }
    t26_candidates_free(&out);
    options.flags = 0u;
    CHECK_INT(t26_query(engine, "zh", &options, &out), T26_OK);
    CHECK_INT(count_kind(&out, T26_CAND_FUZZY), 0);
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_abbreviation_switch(void) {
    t26_engine_t *engine = make_engine();
    t26_query_options_t options;
    t26_candidates_t out = {NULL, 0u, 0u};
    size_t i;
    if (engine == NULL) return;
    t26_query_options_init(&options);
    options.flags = (uint32_t)(T26_QUERY_NO_ABBREVIATION | T26_QUERY_NO_FUZZY);
    CHECK_INT(t26_query(engine, "zhongg", &options, &out), T26_OK);
    CHECK(out.count > 0u);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, T26_CAND_COMPLETION);
    CHECK_STR(out.items[0].keys, "zhongguo");
    for (i = 0; i < out.count; ++i) CHECK_INT(out.items[i].abbreviated, 0);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zg", &options, &out), T26_OK);
    CHECK_INT(out.count, 0);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "zhongguo", &options, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].abbreviated, 0);
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_query_options(void) {
    t26_engine_t *engine = make_engine();
    t26_query_options_t options;
    t26_candidates_t out = {NULL, 0u, 0u};
    if (engine == NULL) return;
    t26_query_options_init(&options);
    options.max_candidates = 3;
    CHECK_INT(t26_query(engine, "zg", &options, &out), T26_OK);
    CHECK_INT(out.count, 3);
    t26_candidates_free(&out);
    options.max_candidates = 1000;
    CHECK_INT(t26_query(engine, "zg", &options, &out), T26_OK);
    CHECK(out.count > 3u && out.count <= T26_MAX_CANDIDATES);
    t26_candidates_free(&out);
    options.max_candidates = 8;
    options.beam_width = 4;
    CHECK_INT(t26_query(engine, "zhongguo", &options, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    t26_candidates_free(&out);
    options.flags = 0x80000000u;
    CHECK_INT(t26_query(engine, "zg", &options, &out), T26_ERR_INVALID_ARGUMENT);
    CHECK(out.items == NULL && out.count == 0u);
    options.flags = 0u;
    options.struct_size = 3u;
    CHECK_INT(t26_query(engine, "zg", &options, &out), T26_ERR_INVALID_ARGUMENT);
    t26_query_options_init(&options);
    options.struct_size = 0u;
    options.flags = (uint32_t)T26_QUERY_NO_PREDICTION;
    CHECK_INT(t26_query(engine, "", &options, &out), T26_OK);
    CHECK_INT(out.count, 0);
    t26_candidates_free(&out);
    {
        t26_query_options_t zeroed;
        memset(&zeroed, 0, sizeof(zeroed));
        CHECK_INT(t26_query(engine, "zhonhguo", &zeroed, &out), T26_OK);
        CHECK(out.count > 0u);
        CHECK_STR(out.items[0].text, "中国");
        CHECK_INT(out.items[0].kind, T26_CAND_FUZZY);
        t26_candidates_free(&out);
    }
    t26_destroy(engine);
}

static void test_prediction_and_context(void) {
    t26_engine_t *engine = make_engine();
    t26_query_options_t options;
    t26_candidates_t out = {NULL, 0u, 0u};
    double cold_score = 0.0;
    size_t i;
    if (engine == NULL) return;
    CHECK_INT(t26_predict(engine, &out), T26_OK);
    CHECK(out.count >= 8u);
    CHECK_STR(out.items[0].text, "你好");
    for (i = 0; i < out.count; ++i) {
        CHECK_INT(out.items[i].kind, T26_CAND_PREDICTION);
        CHECK(out.items[i].keys[0] != '\0');
        CHECK(out.items[i].pinyin[0] != '\0');
        CHECK_INT(out.items[i].abbreviated, 0);
    }
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好");
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "ma", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "吗");
    cold_score = out.items[0].score;
    t26_candidates_free(&out);
    CHECK_INT(t26_commit(engine, "你好"), T26_OK);
    CHECK_INT(t26_predict(engine, &out), T26_OK);
    CHECK_STR(out.items[0].text, "吗");
    CHECK(find_text(&out, "世界") != NULL);
    CHECK(find_text(&out, "朋友") != NULL);
    for (i = 0; i < out.count; ++i) CHECK_INT(out.items[i].kind, T26_CAND_PREDICTION);
    t26_candidates_free(&out);
    CHECK_INT(t26_query(engine, "ma", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "吗");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    CHECK(out.items[0].score > cold_score + 2.0);
    t26_candidates_free(&out);
    CHECK_INT(t26_reset_context(engine), T26_OK);
    CHECK_INT(t26_predict(engine, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好");
    t26_candidates_free(&out);
    {
        static const char *const contexts[] = {
            "你好", "谢谢", "我们", "你们", "他们", "今天", "明天", "怎么", "什么",
            "为什么", "可以", "一起", "我", "你", "他", "她", "中国", "人工智能",
            "工作", "学习", "晚安", "对不起", "没问题", "好的", "欢迎使用", "拼音", "输入法"
        };
        for (i = 0; i < sizeof(contexts) / sizeof(contexts[0]); ++i) {
            CHECK_INT(t26_commit(engine, contexts[i]), T26_OK);
            CHECK_INT(t26_predict(engine, &out), T26_OK);
            CHECK(out.count > 0u);
            if (out.count > 0u) {
                CHECK_INT(out.items[0].kind, T26_CAND_PREDICTION);
                CHECK(out.items[0].keys[0] != '\0');
            }
            t26_candidates_free(&out);
        }
    }
    t26_query_options_init(&options);
    options.flags = (uint32_t)T26_QUERY_NO_PREDICTION;
    CHECK_INT(t26_commit(engine, "你好"), T26_OK);
    CHECK_INT(t26_query(engine, "", &options, &out), T26_OK);
    CHECK_INT(out.count, 0);
    t26_candidates_free(&out);
    CHECK_INT(t26_predict(NULL, &out), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_predict(engine, NULL), T26_ERR_INVALID_ARGUMENT);
    t26_destroy(engine);
}

static void test_user_learning(void) {
    t26_engine_t *engine = make_engine();
    t26_candidates_t out = {NULL, 0u, 0u};
    t26_stats_t stats;
    int i;
    if (engine == NULL) return;
    CHECK_INT(t26_query(engine, "ma", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "吗");
    t26_candidates_free(&out);
    for (i = 0; i < 5; ++i) {
        CHECK_INT(t26_reset_context(engine), T26_OK);
        CHECK_INT(t26_commit(engine, "妈"), T26_OK);
    }
    CHECK_INT(t26_reset_context(engine), T26_OK);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK_INT(stats.user_words, 1);
    CHECK_INT(stats.user_bigrams, 0);
    CHECK_INT(t26_query(engine, "ma", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "妈");
    CHECK_INT(out.items[0].kind, T26_CAND_EXACT);
    t26_candidates_free(&out);
    CHECK_INT(t26_predict(engine, &out), T26_OK);
    CHECK_STR(out.items[0].text, "妈");
    t26_candidates_free(&out);
    CHECK_INT(t26_clear_user_model(engine), T26_OK);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK_INT(stats.user_words, 0);
    CHECK_INT(stats.user_bigrams, 0);
    CHECK_INT(t26_query(engine, "ma", NULL, &out), T26_OK);
    CHECK_STR(out.items[0].text, "吗");
    t26_candidates_free(&out);
    CHECK_INT(t26_commit(engine, "你好"), T26_OK);
    CHECK_INT(t26_commit(engine, "中国"), T26_OK);
    CHECK_INT(t26_commit(engine, "你好"), T26_OK);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(stats.user_bigrams, 2);
    CHECK_INT(t26_predict(engine, &out), T26_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK(find_text(&out, "吗") != NULL);
    t26_candidates_free(&out);
    CHECK_INT(t26_reset_context(engine), T26_OK);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(stats.user_bigrams, 2);
    CHECK_INT(t26_clear_user_model(engine), T26_OK);
    CHECK_INT(t26_predict(engine, &out), T26_OK);
    CHECK_STR(out.items[0].text, "你好");
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void test_commit_validation_and_stats(void) {
    t26_engine_t *engine = make_engine();
    t26_stats_t stats;
    t26_candidates_t out;
    char too_long[T26_TEXT_CAP + 1u];
    char max_ok[T26_TEXT_CAP];
    if (engine == NULL) return;
    CHECK_INT(t26_get_stats(NULL, &stats), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_get_stats(engine, NULL), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK(stats.entries >= 21000u && stats.entries <= 25000u);
    CHECK(stats.characters >= 3400u);
    CHECK_INT(stats.words, stats.entries - stats.characters);
    CHECK(stats.forms >= 130000u);
    CHECK(stats.trie_nodes >= 150000u);
    CHECK_INT(stats.user_words, 0);
    CHECK_INT(stats.user_bigrams, 0);
    CHECK_INT(t26_commit(NULL, "你好"), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_commit(engine, NULL), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_commit(engine, ""), T26_ERR_INVALID_ARGUMENT);
    memset(too_long, 'a', sizeof(too_long));
    too_long[sizeof(too_long) - 1u] = '\0';
    CHECK_INT(t26_commit(engine, too_long), T26_ERR_INVALID_ARGUMENT);
    memset(max_ok, 'a', sizeof(max_ok));
    max_ok[sizeof(max_ok) - 1u] = '\0';
    CHECK_INT(t26_commit(engine, max_ok), T26_OK);
    CHECK_INT(t26_reset_context(engine), T26_OK);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK_INT(stats.user_words, 1);
    CHECK_INT(t26_commit(engine, "中国"), T26_OK);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(t26_commit(engine, "中国"), T26_OK);
    CHECK_INT(t26_get_stats(engine, &stats), T26_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(stats.user_bigrams, 1);
    CHECK_INT(t26_reset_context(NULL), T26_ERR_INVALID_ARGUMENT);
    CHECK_INT(t26_clear_user_model(NULL), T26_ERR_INVALID_ARGUMENT);
    out.items = NULL; out.count = 0u; out.capacity = 0u;
    t26_candidates_free(&out);
    t26_candidates_free(&out);
    t26_candidates_free(NULL);
    t26_destroy(NULL);
    t26_destroy(engine);
}

static void test_maximum_input_and_separators(void) {
    t26_engine_t *engine = make_engine();
    t26_candidates_t out = {NULL, 0u, 0u};
    char letters[T26_MAX_INPUT_LETTERS + 2u];
    char spaced[T26_MAX_INPUT_LETTERS * 2u + 2u];
    size_t i;
    if (engine == NULL) return;
    for (i = 0; i < T26_MAX_INPUT_LETTERS; ++i) letters[i] = 'a';
    letters[T26_MAX_INPUT_LETTERS] = '\0';
    CHECK_INT(t26_query(engine, letters, NULL, &out), T26_OK);
    t26_candidates_free(&out);
    for (i = 0; i < T26_MAX_INPUT_LETTERS; ++i) {
        spaced[i * 2u] = letters[i];
        spaced[i * 2u + 1u] = (i % 3u == 0u) ? '\'' : ' ';
    }
    spaced[T26_MAX_INPUT_LETTERS * 2u] = '\0';
    CHECK_INT(t26_query(engine, spaced, NULL, &out), T26_OK);
    t26_candidates_free(&out);
    letters[T26_MAX_INPUT_LETTERS] = 'a';
    letters[T26_MAX_INPUT_LETTERS + 1u] = '\0';
    CHECK_INT(t26_query(engine, letters, NULL, &out), T26_ERR_INPUT_TOO_LONG);
    t26_candidates_free(&out);
    t26_destroy(engine);
}

static void run_test(const char *name, void (*test_function)(void)) {
    int before_failures = g_failures;
    int before_checks = g_checks;
    test_function();
    printf("%-42s %s (%d checks)\n", name, g_failures == before_failures ? "PASS" : "FAIL",
           g_checks - before_checks);
    fflush(stdout);
}

int main(void) {
    printf("t26 %s — UCRT64 C11 unit tests\n", t26_version());
    run_test("version_and_options", test_version_and_options);
    run_test("input_validation", test_input_validation);
    run_test("full_pinyin", test_full_pinyin);
    run_test("abbreviation_and_mixed", test_abbreviation_and_mixed);
    run_test("completion", test_completion);
    run_test("boundaries", test_boundaries);
    run_test("fuzzy", test_fuzzy);
    run_test("abbreviation_switch", test_abbreviation_switch);
    run_test("query_options", test_query_options);
    run_test("prediction_and_context", test_prediction_and_context);
    run_test("user_learning", test_user_learning);
    run_test("commit_validation_and_stats", test_commit_validation_and_stats);
    run_test("maximum_input_and_separators", test_maximum_input_and_separators);
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
