#include "pinyin9.h"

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
        fprintf(stderr, "  [FAIL] %s:%d: %s = %lld, expected %lld\n", \
                __FILE__, __LINE__, #actual, a_, e_); \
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

static const pinyin9_candidate_t *find_text(const pinyin9_candidates_t *out, const char *text) {
    size_t i;
    for (i = 0; i < out->count; ++i) {
        if (strcmp(out->items[i].text, text) == 0) {
            return &out->items[i];
        }
    }
    return NULL;
}

static int count_kind(const pinyin9_candidates_t *out, pinyin9_candidate_kind_t kind) {
    size_t i;
    int count = 0;
    for (i = 0; i < out->count; ++i) {
        if (out->items[i].kind == kind) {
            ++count;
        }
    }
    return count;
}

static int edit_distance_at_most_one(const char *a, const char *b) {
    size_t la = strlen(a);
    size_t lb = strlen(b);
    size_t i = 0;
    size_t j = 0;
    int edits = 0;
    if (la > lb + 1u || lb > la + 1u) {
        return 0;
    }
    while (i < la && j < lb) {
        if (a[i] == b[j]) {
            ++i;
            ++j;
            continue;
        }
        if (++edits > 1) {
            return 0;
        }
        if (la > lb) {
            ++i;
        } else if (lb > la) {
            ++j;
        } else {
            ++i;
            ++j;
        }
    }
    if (i < la || j < lb) {
        ++edits;
    }
    return edits <= 1;
}

static pinyin9_t *make_engine(void) {
    pinyin9_t *engine = pinyin9_create();
    if (engine == NULL) {
        fprintf(stderr, "  [FAIL] pinyin9_create returned NULL\n");
        ++g_failures;
    }
    return engine;
}

static void test_version_and_mapping(void) {
    char digits[32];
    CHECK_STR(pinyin9_version(), PINYIN9_VERSION_STRING);
    CHECK_STR(pinyin9_candidate_kind_name(PY9_CAND_COMPLETION), "completion");
    CHECK_STR(pinyin9_candidate_kind_name(PY9_CAND_FUZZY), "fuzzy");
    CHECK(strlen(pinyin9_strerror(PY9_ERR_INVALID_DIGIT)) > 0u);
    CHECK_INT(pinyin9_letter_to_digit('a'), 2);
    CHECK_INT(pinyin9_letter_to_digit('C'), 2);
    CHECK_INT(pinyin9_letter_to_digit('s'), 7);
    CHECK_INT(pinyin9_letter_to_digit('t'), 8);
    CHECK_INT(pinyin9_letter_to_digit('V'), 8);
    CHECK_INT(pinyin9_letter_to_digit('z'), 9);
    CHECK_INT(pinyin9_letter_to_digit('1'), -1);
    CHECK_INT(pinyin9_letter_to_digit('@'), -1);
    CHECK_INT(pinyin9_pinyin_to_digits("zhong guo", digits, sizeof(digits)), PY9_OK);
    CHECK_STR(digits, "94664486");
    CHECK_INT(pinyin9_pinyin_to_digits("Xi'an", digits, sizeof(digits)), PY9_OK);
    CHECK_STR(digits, "9426");
    CHECK_INT(pinyin9_pinyin_to_digits("lv", digits, sizeof(digits)), PY9_OK);
    CHECK_STR(digits, "58");
    CHECK_INT(pinyin9_pinyin_to_digits("", digits, sizeof(digits)), PY9_ERR_INVALID_PINYIN);
    CHECK_INT(pinyin9_pinyin_to_digits("ni3", digits, sizeof(digits)), PY9_ERR_INVALID_PINYIN);
    CHECK_INT(pinyin9_pinyin_to_digits("ni", NULL, 4u), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_pinyin_to_digits(NULL, digits, sizeof(digits)), PY9_ERR_INVALID_ARGUMENT);
    {
        char tiny[3];
        CHECK_INT(pinyin9_pinyin_to_digits("nihao", tiny, sizeof(tiny)), PY9_ERR_BUFFER_TOO_SMALL);
        CHECK_STR(tiny, "");
        tiny[0] = 'x';
        CHECK_INT(pinyin9_pinyin_to_digits("nihao", tiny, 0u), PY9_ERR_BUFFER_TOO_SMALL);
        CHECK_INT(tiny[0], 'x');
    }
}

static void test_input_validation(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_query_options_t options;
    pinyin9_candidates_t out;
    char long_input[80];
    size_t i;
    if (engine == NULL) return;
    pinyin9_query_options_init(&options);
    options.max_candidates = 64;
    out.items = (pinyin9_candidate_t *)(uintptr_t)1;
    out.count = 99u;
    CHECK_INT(pinyin9_query(engine, "1", NULL, &out), PY9_ERR_INVALID_DIGIT);
    CHECK(out.items == NULL && out.count == 0u);
    CHECK_INT(pinyin9_query(engine, "946x", NULL, &out), PY9_ERR_INVALID_DIGIT);
    CHECK_INT(pinyin9_query(engine, "94 26", &options, &out), PY9_OK);
    CHECK(out.count > 0u);
    CHECK_STR(out.items[0].text, "小");
    CHECK(find_text(&out, "西安") != NULL);
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(engine, "94'26", &options, &out), PY9_OK);
    CHECK(find_text(&out, "西安") != NULL);
    pinyin9_candidates_free(&out);
    for (i = 0; i < 65u; ++i) long_input[i] = '2';
    long_input[65] = '\0';
    CHECK_INT(pinyin9_query(engine, long_input, NULL, &out), PY9_ERR_INPUT_TOO_LONG);
    CHECK(out.items == NULL && out.count == 0u);
    long_input[64] = '\0';
    CHECK_INT(pinyin9_query(engine, long_input, NULL, &out), PY9_OK);
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(NULL, "94", NULL, &out), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_query(engine, NULL, NULL, &out), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_query(engine, "94", NULL, NULL), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_query(engine, "  ' ", NULL, &out), PY9_OK);
    CHECK(out.count > 0u);
    CHECK_INT(out.items[0].kind, PY9_CAND_PREDICTION);
    pinyin9_candidates_free(&out);
    pinyin9_destroy(engine);
}

static void test_exact_and_sentence(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    size_t i;
    if (engine == NULL) return;
    CHECK_INT(pinyin9_query(engine, "94664486", NULL, &out), PY9_OK);
    CHECK(out.count >= 1u);
    CHECK_STR(out.items[0].text, "中国");
    CHECK_INT(out.items[0].kind, PY9_CAND_EXACT);
    CHECK_STR(out.items[0].pinyin, "zhong guo");
    CHECK_STR(out.items[0].digits, "94664486");
    CHECK_INT(out.items[0].correction_distance, 0);
    pinyin9_candidates_free(&out);

    CHECK_INT(pinyin9_query(engine, "744", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "是");
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(engine, "33", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "的");
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(engine, "64426", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "你好");
    CHECK_INT(out.items[0].kind, PY9_CAND_EXACT);
    pinyin9_candidates_free(&out);

    CHECK_INT(pinyin9_query(engine, "962464", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "我爱你");
    CHECK_STR(out.items[0].pinyin, "wo ai ni");
    CHECK_INT(out.items[0].kind, PY9_CAND_EXACT);
    for (i = 0; i < out.count; ++i) {
        CHECK(strlen(out.items[i].text) < PY9_TEXT_CAP);
        CHECK(strlen(out.items[i].pinyin) < PY9_PINYIN_CAP);
        CHECK(strlen(out.items[i].digits) < PY9_DIGITS_CAP);
        if (i > 0u) CHECK(out.items[i - 1u].score >= out.items[i].score - 1e-12);
        if (i > 0u) CHECK(strcmp(out.items[i - 1u].text, out.items[i].text) != 0);
    }
    pinyin9_candidates_free(&out);

    CHECK_INT(pinyin9_query(engine, "5468426842674436426", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "今天天气很好");
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(engine, "969426464", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "我想你");
    pinyin9_candidates_free(&out);

    pinyin9_destroy(engine);
}

static void test_ambiguity_and_ngram_composition(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_query_options_t options;
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    const pinyin9_candidate_t *first;
    const pinyin9_candidate_t *xian;
    if (engine == NULL) return;
    pinyin9_query_options_init(&options);
    options.max_candidates = 64;
    CHECK_INT(pinyin9_query(engine, "9426", &options, &out), PY9_OK);
    first = find_text(&out, "先");
    xian = find_text(&out, "西安");
    CHECK(first != NULL);
    CHECK(xian != NULL);
    if (first != NULL) {
        CHECK_STR(first->digits, "9426");
        CHECK_STR(first->pinyin, "xian");
        CHECK_INT(first->kind, PY9_CAND_EXACT);
    }
    if (xian != NULL) {
        CHECK_STR(xian->digits, "9426");
        CHECK_STR(xian->pinyin, "xi an");
        CHECK_INT(xian->kind, PY9_CAND_EXACT);
    }
    pinyin9_candidates_free(&out);
    /* 词库未收录的新搭配仍可由单字/双字词组合出来，不要求它排第一。 */
    CHECK_INT(pinyin9_query(engine, "962447464486", NULL, &out), PY9_OK);
    CHECK(out.count > 0u);
    CHECK_INT(out.items[0].kind, PY9_CAND_EXACT);
    pinyin9_candidates_free(&out);
    pinyin9_destroy(engine);
}

static void test_completion(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_query_options_t options;
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    const pinyin9_candidate_t *c;
    if (engine == NULL) return;
    CHECK_INT(pinyin9_query(engine, "9466", NULL, &out), PY9_OK);
    CHECK(out.count >= 2u);
    CHECK_STR(out.items[0].text, "中");
    CHECK_INT(out.items[0].kind, PY9_CAND_COMPLETION);
    CHECK_STR(out.items[0].digits, "94664");
    CHECK_STR(out.items[0].pinyin, "zhong");
    c = find_text(&out, "中国");
    CHECK(c != NULL);
    if (c != NULL) {
        CHECK_INT(c->kind, PY9_CAND_COMPLETION);
        CHECK_STR(c->digits, "94664486");
        CHECK_STR(c->pinyin, "zhong guo");
        CHECK(strncmp(c->digits, "9466", 4u) == 0);
    }
    pinyin9_candidates_free(&out);

    pinyin9_query_options_init(&options);
    options.max_candidates = 64;
    CHECK_INT(pinyin9_query(engine, "94", &options, &out), PY9_OK);
    CHECK(find_text(&out, "一") != NULL);
    c = find_text(&out, "想");
    CHECK(c != NULL);
    if (c != NULL) {
        CHECK_INT(c->kind, PY9_CAND_COMPLETION);
        CHECK_STR(c->digits, "94264");
    }
    c = find_text(&out, "下");
    CHECK(c != NULL);
    if (c != NULL) CHECK_STR(c->digits, "942");
    pinyin9_candidates_free(&out);

    options.flags = (uint32_t)PY9_QUERY_NO_COMPLETION;
    CHECK_INT(pinyin9_query(engine, "9466", &options, &out), PY9_OK);
    CHECK(out.count > 0u);
    CHECK_INT(count_kind(&out, PY9_CAND_COMPLETION), 0);
    {
        size_t i;
        for (i = 0; i < out.count; ++i) {
            CHECK_INT(out.items[i].kind, PY9_CAND_EXACT);
            CHECK_STR(out.items[i].digits, "9466");
        }
    }
    CHECK(find_text(&out, "一末") != NULL);
    pinyin9_candidates_free(&out);

    CHECK_INT(pinyin9_query(engine, "94", &options, &out), PY9_OK);
    CHECK(out.count > 0u);
    CHECK_INT(count_kind(&out, PY9_CAND_COMPLETION), 0);
    CHECK(find_text(&out, "想") == NULL);
    CHECK(find_text(&out, "一") != NULL);
    pinyin9_candidates_free(&out);
    pinyin9_destroy(engine);
}

static void test_fuzzy_fallback(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_query_options_t options;
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    const pinyin9_candidate_t *c;
    size_t i;
    if (engine == NULL) return;
    pinyin9_query_options_init(&options);
    options.max_candidates = 64;

    CHECK_INT(pinyin9_query(engine, "64427", &options, &out), PY9_OK);
    CHECK(out.count > 0u);
    CHECK_STR(out.items[0].text, "你好");
    CHECK_INT(out.items[0].kind, PY9_CAND_FUZZY);
    CHECK_INT(out.items[0].correction_distance, 1);
    CHECK_STR(out.items[0].digits, "64426");
    for (i = 0; i < out.count; ++i) {
        if (out.items[i].kind == PY9_CAND_FUZZY) {
            CHECK_INT(out.items[i].correction_distance, 1);
            CHECK(edit_distance_at_most_one("64427", out.items[i].digits));
        }
        if (i > 0u) CHECK(out.items[i - 1u].score >= out.items[i].score - 1e-12);
    }
    pinyin9_candidates_free(&out);

    /* 多打一位：644267 删去结尾 7 后得到 ni hao。 */
    CHECK_INT(pinyin9_query(engine, "644267", &options, &out), PY9_OK);
    c = find_text(&out, "你好");
    CHECK(c != NULL);
    if (c != NULL) {
        CHECK_INT(c->kind, PY9_CAND_FUZZY);
        CHECK_STR(c->digits, "64426");
        CHECK(edit_distance_at_most_one("644267", c->digits));
    }
    CHECK_STR(out.items[0].text, "你好");
    pinyin9_candidates_free(&out);

    /* 多打一位且误键：6442667 -> 你好吗 */
    CHECK_INT(pinyin9_query(engine, "6442667", &options, &out), PY9_OK);
    CHECK(out.count > 0u);
    CHECK_STR(out.items[0].text, "你好吗");
    CHECK_INT(out.items[0].kind, PY9_CAND_FUZZY);
    CHECK_STR(out.items[0].digits, "6442662");
    pinyin9_candidates_free(&out);

    options.flags = (uint32_t)PY9_QUERY_NO_FUZZY;
    CHECK_INT(pinyin9_query(engine, "64427", &options, &out), PY9_OK);
    CHECK_INT(count_kind(&out, PY9_CAND_FUZZY), 0);
    CHECK(find_text(&out, "你好") == NULL);
    pinyin9_candidates_free(&out);

    options.flags = (uint32_t)PY9_QUERY_FORCE_FUZZY;
    CHECK_INT(pinyin9_query(engine, "64426", &options, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "你好");
    CHECK_INT(out.items[0].kind, PY9_CAND_EXACT);
    CHECK(count_kind(&out, PY9_CAND_FUZZY) > 0);
    for (i = 0; i < out.count; ++i) {
        if (out.items[i].kind == PY9_CAND_FUZZY) {
            CHECK(edit_distance_at_most_one("64426", out.items[i].digits));
            CHECK(strcmp(out.items[i].text, "你好") != 0);
        }
    }
    pinyin9_candidates_free(&out);

    options.flags = 0u;
    CHECK_INT(pinyin9_query(engine, "94", &options, &out), PY9_OK);
    CHECK_INT(count_kind(&out, PY9_CAND_FUZZY), 0);
    pinyin9_candidates_free(&out);
    pinyin9_destroy(engine);
}

static void test_query_options_and_limits(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_query_options_t options;
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    if (engine == NULL) return;
    pinyin9_query_options_init(&options);
    CHECK_INT(options.struct_size, sizeof(options));
    CHECK_INT(options.max_candidates, 20);
    CHECK_INT(options.beam_width, 24);
    CHECK_INT(options.fuzzy_min_exact, 6);
    options.max_candidates = 3;
    CHECK_INT(pinyin9_query(engine, "94", &options, &out), PY9_OK);
    CHECK_INT(out.count, 3);
    pinyin9_candidates_free(&out);
    options.max_candidates = 1000;
    CHECK_INT(pinyin9_query(engine, "94", &options, &out), PY9_OK);
    CHECK(out.count > 3u && out.count <= PY9_MAX_CANDIDATES);
    pinyin9_candidates_free(&out);
    options.max_candidates = 8;
    options.beam_width = 4;
    CHECK_INT(pinyin9_query(engine, "94664486", &options, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "中国");
    pinyin9_candidates_free(&out);
    options.flags = 0x80000000u;
    CHECK_INT(pinyin9_query(engine, "94", &options, &out), PY9_ERR_INVALID_ARGUMENT);
    CHECK(out.items == NULL && out.count == 0u);
    options.flags = 0u;
    options.struct_size = 3u;
    CHECK_INT(pinyin9_query(engine, "94", &options, &out), PY9_ERR_INVALID_ARGUMENT);
    pinyin9_query_options_init(&options);
    options.struct_size = 0u;
    options.flags = (uint32_t)PY9_QUERY_NO_PREDICTION;
    CHECK_INT(pinyin9_query(engine, "", &options, &out), PY9_OK);
    CHECK_INT(out.count, 0);
    CHECK(out.items == NULL);
    pinyin9_candidates_free(&out);
    {
        pinyin9_query_options_t zeroed;
        memset(&zeroed, 0, sizeof(zeroed));
        CHECK_INT(pinyin9_query(engine, "64427", &zeroed, &out), PY9_OK);
        CHECK(out.count > 0u);
        CHECK_STR(out.items[0].text, "你好");
        pinyin9_candidates_free(&out);
    }
    pinyin9_destroy(engine);
}

static void test_prediction_and_context(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_query_options_t options;
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    size_t i;
    if (engine == NULL) return;
    CHECK_INT(pinyin9_predict(engine, &out), PY9_OK);
    CHECK(out.count >= 8u);
    CHECK_STR(out.items[0].text, "你好");
    for (i = 0; i < out.count; ++i) {
        CHECK_INT(out.items[i].kind, PY9_CAND_PREDICTION);
        CHECK(out.items[i].digits[0] != '\0');
        CHECK(out.items[i].pinyin[0] != '\0');
    }
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(engine, "", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "你好");
    pinyin9_candidates_free(&out);

    CHECK_INT(pinyin9_query(engine, "62", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "那");
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_commit(engine, "你好"), PY9_OK);
    CHECK_INT(pinyin9_predict(engine, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "吗");
    CHECK(find_text(&out, "世界") != NULL);
    CHECK(find_text(&out, "朋友") != NULL);
    for (i = 0; i < out.count; ++i) CHECK_INT(out.items[i].kind, PY9_CAND_PREDICTION);
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(engine, "62", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "吗");
    CHECK_INT(out.items[0].kind, PY9_CAND_EXACT);
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_reset_context(engine), PY9_OK);
    CHECK_INT(pinyin9_predict(engine, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "你好");
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_query(engine, "62", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "那");
    pinyin9_candidates_free(&out);

    /* 每个内置上下文都应至少产生一个有拼音、有数字串的预测。 */
    {
        static const char *const contexts[] = {
            "你好", "谢谢", "我们", "你们", "他们", "今天", "明天", "怎么", "什么",
            "为什么", "可以", "一起", "我", "你", "他", "她", "中国", "人工智能",
            "工作", "学习", "晚安", "对不起", "没问题", "好的", "欢迎使用", "拼音", "输入法"
        };
        for (i = 0; i < sizeof(contexts) / sizeof(contexts[0]); ++i) {
            CHECK_INT(pinyin9_commit(engine, contexts[i]), PY9_OK);
            CHECK_INT(pinyin9_predict(engine, &out), PY9_OK);
            CHECK(out.count > 0u);
            if (out.count > 0u) {
                CHECK_INT(out.items[0].kind, PY9_CAND_PREDICTION);
                CHECK(out.items[0].digits[0] != '\0');
            }
            pinyin9_candidates_free(&out);
        }
    }
    pinyin9_query_options_init(&options);
    options.flags = (uint32_t)PY9_QUERY_NO_PREDICTION;
    CHECK_INT(pinyin9_commit(engine, "你好"), PY9_OK);
    CHECK_INT(pinyin9_query(engine, "", &options, &out), PY9_OK);
    CHECK_INT(out.count, 0);
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_predict(NULL, &out), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_predict(engine, NULL), PY9_ERR_INVALID_ARGUMENT);
    pinyin9_destroy(engine);
}

static void test_user_learning(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    pinyin9_stats_t stats;
    int i;
    if (engine == NULL) return;
    CHECK_INT(pinyin9_query(engine, "62", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "那");
    pinyin9_candidates_free(&out);
    /* 反复手动选择“吗”：无上下文时也应逐渐把它提升到首位。 */
    for (i = 0; i < 5; ++i) {
        CHECK_INT(pinyin9_reset_context(engine), PY9_OK);
        CHECK_INT(pinyin9_commit(engine, "吗"), PY9_OK);
    }
    CHECK_INT(pinyin9_reset_context(engine), PY9_OK);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK_INT(stats.user_words, 1);
    CHECK_INT(stats.user_bigrams, 0);
    CHECK_INT(pinyin9_query(engine, "62", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "吗");
    CHECK_INT(out.items[0].kind, PY9_CAND_EXACT);
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_predict(engine, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "吗");
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_clear_user_model(engine), PY9_OK);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK_INT(stats.user_words, 0);
    CHECK_INT(stats.user_bigrams, 0);
    CHECK_INT(pinyin9_query(engine, "62", NULL, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "那");
    pinyin9_candidates_free(&out);

    /* 二元学习：教会“你好 -> 中国”，预测时它会排在内置“吗”之前。 */
    CHECK_INT(pinyin9_commit(engine, "你好"), PY9_OK);
    CHECK_INT(pinyin9_commit(engine, "中国"), PY9_OK);
    CHECK_INT(pinyin9_commit(engine, "你好"), PY9_OK);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(stats.user_bigrams, 2);
    CHECK_INT(pinyin9_predict(engine, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "中国");
    CHECK(find_text(&out, "吗") != NULL);
    pinyin9_candidates_free(&out);
    CHECK_INT(pinyin9_reset_context(engine), PY9_OK);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(stats.user_bigrams, 2);
    CHECK_INT(pinyin9_clear_user_model(engine), PY9_OK);
    CHECK_INT(pinyin9_predict(engine, &out), PY9_OK);
    CHECK_STR(out.items[0].text, "你好");
    pinyin9_candidates_free(&out);
    pinyin9_destroy(engine);
}

static void test_commit_validation_and_stats(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_stats_t stats;
    pinyin9_candidates_t out;
    char too_long[PY9_TEXT_CAP + 1u];
    char max_ok[PY9_TEXT_CAP];
    if (engine == NULL) return;
    CHECK_INT(pinyin9_get_stats(NULL, &stats), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_get_stats(engine, NULL), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK(stats.entries >= 20000u && stats.entries <= 25000u);
    CHECK(stats.characters >= 3400u);
    CHECK_INT(stats.words, stats.entries - stats.characters);
    CHECK(stats.trie_nodes > stats.entries);
    CHECK_INT(stats.user_words, 0);
    CHECK_INT(stats.user_bigrams, 0);
    CHECK_INT(pinyin9_commit(NULL, "你好"), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_commit(engine, NULL), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_commit(engine, ""), PY9_ERR_INVALID_ARGUMENT);
    memset(too_long, 'a', sizeof(too_long));
    too_long[sizeof(too_long) - 1u] = '\0';
    CHECK_INT(pinyin9_commit(engine, too_long), PY9_ERR_INVALID_ARGUMENT);
    memset(max_ok, 'a', sizeof(max_ok));
    max_ok[sizeof(max_ok) - 1u] = '\0';
    CHECK_INT(pinyin9_commit(engine, max_ok), PY9_OK);
    CHECK_INT(pinyin9_reset_context(engine), PY9_OK);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK_INT(stats.user_words, 1);
    CHECK_INT(pinyin9_commit(engine, "中国"), PY9_OK);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(pinyin9_commit(engine, "中国"), PY9_OK);
    CHECK_INT(pinyin9_get_stats(engine, &stats), PY9_OK);
    CHECK_INT(stats.user_words, 2);
    CHECK_INT(stats.user_bigrams, 1);
    CHECK_INT(pinyin9_reset_context(NULL), PY9_ERR_INVALID_ARGUMENT);
    CHECK_INT(pinyin9_clear_user_model(NULL), PY9_ERR_INVALID_ARGUMENT);
    out.items = NULL; out.count = 0u; out.capacity = 0u;
    pinyin9_candidates_free(&out);
    pinyin9_candidates_free(&out);
    pinyin9_candidates_free(NULL);
    pinyin9_destroy(NULL);
    pinyin9_destroy(engine);
}

static void test_maximum_input_and_separators(void) {
    pinyin9_t *engine = make_engine();
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    char digits[PY9_MAX_INPUT_DIGITS + 1u];
    char spaced[PY9_MAX_INPUT_DIGITS * 2u + 1u];
    size_t i;
    if (engine == NULL) return;
    for (i = 0; i < PY9_MAX_INPUT_DIGITS; ++i) digits[i] = (i % 2u == 0u) ? '9' : '4';
    digits[PY9_MAX_INPUT_DIGITS] = '\0';
    CHECK_INT(pinyin9_query(engine, digits, NULL, &out), PY9_OK);
    CHECK(out.count > 0u);
    pinyin9_candidates_free(&out);
    for (i = 0; i < PY9_MAX_INPUT_DIGITS; ++i) {
        spaced[i * 2u] = digits[i];
        spaced[i * 2u + 1u] = (i % 3u == 0u) ? '\'' : ' ';
    }
    spaced[PY9_MAX_INPUT_DIGITS * 2u] = '\0';
    CHECK_INT(pinyin9_query(engine, spaced, NULL, &out), PY9_OK);
    CHECK(out.count > 0u);
    pinyin9_candidates_free(&out);
    digits[PY9_MAX_INPUT_DIGITS - 1u] = '2';
    CHECK_INT(pinyin9_query(engine, digits, NULL, &out), PY9_OK);
    pinyin9_candidates_free(&out);
    pinyin9_destroy(engine);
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
    printf("pinyin9 %s — UCRT64 C11 unit tests\n", pinyin9_version());
    run_test("version_and_mapping", test_version_and_mapping);
    run_test("input_validation", test_input_validation);
    run_test("exact_and_sentence", test_exact_and_sentence);
    run_test("ambiguity_and_ngram_composition", test_ambiguity_and_ngram_composition);
    run_test("completion", test_completion);
    run_test("fuzzy_fallback", test_fuzzy_fallback);
    run_test("query_options_and_limits", test_query_options_and_limits);
    run_test("prediction_and_context", test_prediction_and_context);
    run_test("user_learning", test_user_learning);
    run_test("commit_validation_and_stats", test_commit_validation_and_stats);
    run_test("maximum_input_and_separators", test_maximum_input_and_separators);
    printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
