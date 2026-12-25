#include "t26_internal.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define T26_DEFAULT_MAX_CANDIDATES 20
#define T26_DEFAULT_BEAM_WIDTH 24
#define T26_DEFAULT_FUZZY_MIN_EXACT 6
#define T26_FUZZY_BEAM_WIDTH 8
#define T26_BUILTIN_NEXT_BONUS 2.2
#define T26_BUILTIN_NEXT_STEP 0.15
#define T26_UNIGRAM_BOOST_STEP 0.8
#define T26_UNIGRAM_BOOST_MAX 4.0
#define T26_UNIGRAM_SCORE_WEIGHT 0.6
#define T26_BIGRAM_SCORE_WEIGHT 1.2
#define T26_MAX_USER_WORDS 256u
#define T26_MAX_USER_BIGRAMS 256u
#define T26_VEC_MAX 4096u
#define T26_KNOWN_FLAGS (T26_QUERY_NO_COMPLETION | T26_QUERY_NO_ABBREVIATION | \
                         T26_QUERY_NO_FUZZY | T26_QUERY_FORCE_FUZZY | T26_QUERY_NO_PREDICTION)

typedef struct t26_next_rule {
    const char *prev;
    const char *next[4];
} t26_next_rule_t;

static const t26_next_rule_t T26_NEXT_RULES[] = {
    {"你好", {"吗", "世界", "朋友", "谢谢"}},
    {"您好", {"吗", "世界", "朋友", "谢谢"}},
    {"谢谢", {"你", "大家", "支持", "关心"}},
    {"谢谢你", {"的支持", "了", "我们", "大家"}},
    {"再见", {"了", "朋友", "明天见", "珍重"}},
    {"我们", {"一起", "可以", "的", "都"}},
    {"你们", {"好", "的", "可以", "都"}},
    {"他们", {"的", "都", "在", "说"}},
    {"今天", {"天气", "下午", "晚上", "我们"}},
    {"明天", {"见", "天气", "早上", "会"}},
    {"怎么", {"办", "样", "回事", "说"}},
    {"什么", {"时候", "意思", "东西", "事"}},
    {"为什么", {"不", "会", "要", "呢"}},
    {"可以", {"吗", "的", "试试", "一起"}},
    {"一起", {"去", "努力", "加油", "学习"}},
    {"我", {"想", "们", "爱", "的"}},
    {"你", {"好", "们", "在", "的"}},
    {"他", {"们", "的", "说", "在"}},
    {"她", {"的", "们", "说", "在"}},
    {"中国", {"人", "人民", "政府", "的"}},
    {"人工智能", {"技术", "时代", "领域", "的"}},
    {"工作", {"人员", "顺利", "的", "很"}},
    {"学习", {"进步", "方法", "的", "很"}},
    {"晚安", {"好梦", "朋友", "了", "明天见"}},
    {"对不起", {"没关系", "了", "我", "大家"}},
    {"没问题", {"的", "我们", "大家", "了"}},
    {"好的", {"谢谢", "我们", "那", "我"}},
    {"欢迎使用", {"拼音", "九宫格", "智能", "本"}},
    {"拼音", {"输入法", "输入", "学习", "输入引擎"}},
    {"输入法", {"的", "很", "可以", "软件"}},
    {NULL, {NULL, NULL, NULL, NULL}}
};

static const char *const T26_STARTERS[] = {
    "你好", "谢谢", "中国", "我们", "可以", "今天", "明天", "好的", "没问题", "再见"
};

typedef struct t26_path {
    char text[T26_TEXT_CAP];
    char pinyin[T26_PINYIN_CAP];
    char keys[T26_KEYS_CAP];
    char initials[T26_INITIALS_CAP];
    double score;
    int abbreviated;
} t26_path_t;

typedef struct t26_cand_vec {
    t26_candidate_t *items;
    size_t count;
    size_t capacity;
    int32_t *slots;
    size_t slot_capacity;
} t26_cand_vec_t;

static int t26_kind_tier(t26_candidate_kind_t kind) {
    switch (kind) {
    case T26_CAND_EXACT:
    case T26_CAND_PREDICTION:
        return 0;
    case T26_CAND_COMPLETION:
        return 1;
    case T26_CAND_FUZZY:
        return 2;
    default:
        return 3;
    }
}

static int t26_compare_candidate_ptrs(const void *left, const void *right) {
    const t26_candidate_t *a = *(const t26_candidate_t *const *)left;
    const t26_candidate_t *b = *(const t26_candidate_t *const *)right;
    if (a->score != b->score) return a->score > b->score ? -1 : 1;
    if (a->kind != b->kind) {
        int ta = t26_kind_tier(a->kind);
        int tb = t26_kind_tier(b->kind);
        if (ta != tb) return ta < tb ? -1 : 1;
    }
    return strcmp(a->text, b->text);
}

static int t26_vec_reserve(t26_cand_vec_t *vec, size_t wanted) {
    t26_candidate_t *grown;
    size_t new_cap;
    if (wanted <= vec->capacity) return 0;
    if (wanted > T26_VEC_MAX) wanted = T26_VEC_MAX;
    new_cap = vec->capacity == 0u ? 32u : vec->capacity * 2u;
    while (new_cap < wanted) new_cap *= 2u;
    if (new_cap > T26_VEC_MAX) new_cap = T26_VEC_MAX;
    grown = (t26_candidate_t *)realloc(vec->items, new_cap * sizeof(*grown));
    if (grown == NULL) return -1;
    vec->items = grown;
    vec->capacity = new_cap;
    return 0;
}

static uint64_t t26_hash_text(const char *text) {
    uint64_t hash = UINT64_C(1469598103934665603);
    while (*text != '\0') {
        hash ^= (uint64_t)(unsigned char)*text++;
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static int t26_vec_rehash(t26_cand_vec_t *vec, size_t new_slot_capacity) {
    int32_t *slots = (int32_t *)calloc(new_slot_capacity, sizeof(*slots));
    size_t i;
    if (slots == NULL) return -1;
    for (i = 0; i < vec->count; ++i) {
        size_t slot = (size_t)t26_hash_text(vec->items[i].text) & (new_slot_capacity - 1u);
        while (slots[slot] != 0) slot = (slot + 1u) & (new_slot_capacity - 1u);
        slots[slot] = (int32_t)(i + 1u);
    }
    free(vec->slots);
    vec->slots = slots;
    vec->slot_capacity = new_slot_capacity;
    return 0;
}

static void t26_vec_clear(t26_cand_vec_t *vec) {
    vec->count = 0u;
    if (vec->slots != NULL) memset(vec->slots, 0, vec->slot_capacity * sizeof(*vec->slots));
}

static void t26_vec_dispose(t26_cand_vec_t *vec) {
    free(vec->items);
    free(vec->slots);
    memset(vec, 0, sizeof(*vec));
}

static int t26_vec_add(t26_cand_vec_t *vec, const t26_candidate_t *candidate) {
    uint64_t hash = t26_hash_text(candidate->text);
    size_t slot;
    if (vec->slots != NULL) {
        slot = (size_t)hash & (vec->slot_capacity - 1u);
        while (vec->slots[slot] != 0) {
            size_t index = (size_t)(vec->slots[slot] - 1);
            t26_candidate_t *existing = &vec->items[index];
            if (strcmp(existing->text, candidate->text) == 0) {
                int old_tier = t26_kind_tier(existing->kind);
                int new_tier = t26_kind_tier(candidate->kind);
                if (new_tier < old_tier ||
                    (new_tier == old_tier && candidate->score > existing->score)) {
                    *existing = *candidate;
                }
                return 0;
            }
            slot = (slot + 1u) & (vec->slot_capacity - 1u);
        }
    }
    if (vec->count >= T26_VEC_MAX) return 0;
    if (t26_vec_reserve(vec, vec->count + 1u) != 0) return -1;
    if (vec->slot_capacity == 0u || (vec->count + 1u) * 4u > vec->slot_capacity * 3u) {
        size_t new_slot_capacity = vec->slot_capacity == 0u ? 128u : vec->slot_capacity * 2u;
        if (t26_vec_rehash(vec, new_slot_capacity) != 0) return -1;
    }
    slot = (size_t)hash & (vec->slot_capacity - 1u);
    while (vec->slots[slot] != 0) slot = (slot + 1u) & (vec->slot_capacity - 1u);
    vec->items[vec->count] = *candidate;
    vec->slots[slot] = (int32_t)(vec->count + 1u);
    ++vec->count;
    return 0;
}

static int t26_rule_next_index(const char *prev, const char *candidate) {
    size_t r;
    if (prev == NULL || prev[0] == '\0' || candidate == NULL) return -1;
    for (r = 0; T26_NEXT_RULES[r].prev != NULL; ++r) {
        int k;
        if (strcmp(T26_NEXT_RULES[r].prev, prev) != 0) continue;
        for (k = 0; k < 4; ++k) {
            if (T26_NEXT_RULES[r].next[k] != NULL &&
                strcmp(T26_NEXT_RULES[r].next[k], candidate) == 0) return k;
        }
        return -1;
    }
    return -1;
}

static double t26_user_word_boost(const t26_engine_t *engine, const char *text) {
    size_t i;
    for (i = 0; i < engine->user_word_count; ++i) {
        if (strcmp(engine->user_words[i].text, text) == 0) return engine->user_words[i].boost;
    }
    return 0.0;
}

static uint32_t t26_user_pair_count(const t26_engine_t *engine, const char *prev, const char *next) {
    size_t i;
    if (prev[0] == '\0') return 0u;
    for (i = 0; i < engine->user_pair_count; ++i) {
        if (strcmp(engine->user_pairs[i].prev, prev) == 0 &&
            strcmp(engine->user_pairs[i].next, next) == 0) return engine->user_pairs[i].count;
    }
    return 0u;
}

static double t26_context_bonus(const t26_engine_t *engine, const char *candidate) {
    double bonus = 0.0;
    int rule_index = t26_rule_next_index(engine->last_word, candidate);
    uint32_t pairs;
    if (rule_index >= 0) {
        bonus += T26_BUILTIN_NEXT_BONUS - T26_BUILTIN_NEXT_STEP * (double)rule_index;
    }
    pairs = t26_user_pair_count(engine, engine->last_word, candidate);
    if (pairs > 0u) bonus += T26_BIGRAM_SCORE_WEIGHT * log1p((double)pairs);
    bonus += T26_UNIGRAM_SCORE_WEIGHT * t26_user_word_boost(engine, candidate);
    return bonus;
}

void t26_free_user_model(t26_engine_t *engine) {
    if (engine == NULL) return;
    free(engine->user_words);
    free(engine->user_pairs);
    engine->user_words = NULL;
    engine->user_pairs = NULL;
    engine->user_word_count = 0u; engine->user_word_cap = 0u;
    engine->user_pair_count = 0u; engine->user_pair_cap = 0u;
    engine->last_word[0] = '\0';
}

static int t26_boundaries_fit(uint64_t user_boundaries, size_t start, size_t typed_len,
                              uint64_t form_mask) {
    size_t k;
    for (k = 1u; k < typed_len; ++k) {
        if (((user_boundaries >> (start + k)) & UINT64_C(1)) != 0u &&
            ((form_mask >> k) & UINT64_C(1)) == 0u) return 0;
    }
    return 1;
}

static int t26_popcount64(uint64_t value) {
    int count = 0;
    while (value != 0u) {
        value &= value - UINT64_C(1);
        ++count;
    }
    return count;
}

static int t26_append_form(const t26_path_t *source, const t26_engine_t *engine,
                           int32_t form_id, t26_path_t *dest) {
    const t26_form_t *form = &engine->forms[form_id];
    const t26_entry_t *token = &engine->entries[form->token_id];
    size_t text_len = strlen(source->text);
    size_t pinyin_len = strlen(source->pinyin);
    size_t keys_len = strlen(source->keys);
    size_t initials_len = strlen(source->initials);
    size_t token_text_len = token->text_bytes;
    size_t token_pinyin_len = strlen(token->pinyin);
    size_t token_initials_len = strlen(token->initials);
    if (text_len + token_text_len >= T26_TEXT_CAP) return -1;
    if (pinyin_len + (pinyin_len > 0u ? 1u : 0u) + token_pinyin_len >= T26_PINYIN_CAP) return -1;
    if (keys_len + form->length >= T26_KEYS_CAP) return -1;
    if (initials_len + token_initials_len >= T26_INITIALS_CAP) return -1;
    memcpy(dest->text, source->text, text_len);
    memcpy(dest->text + text_len, token->text, token_text_len + 1u);
    memcpy(dest->pinyin, source->pinyin, pinyin_len);
    if (pinyin_len > 0u) dest->pinyin[pinyin_len++] = ' ';
    memcpy(dest->pinyin + pinyin_len, token->pinyin, token_pinyin_len + 1u);
    memcpy(dest->keys, source->keys, keys_len);
    memcpy(dest->keys + keys_len, form->letters, (size_t)form->length + 1u);
    memcpy(dest->initials, source->initials, initials_len);
    memcpy(dest->initials + initials_len, token->initials, token_initials_len + 1u);
    dest->abbreviated = source->abbreviated || form->abbreviated != 0u;
    return 0;
}

static void t26_beam_insert(t26_path_t *layer, int *count, int limit, const t26_path_t *candidate) {
    int i;
    int pos;
    for (i = 0; i < *count; ++i) {
        if (strcmp(layer[i].text, candidate->text) == 0) {
            if (candidate->score > layer[i].score) {
                layer[i] = *candidate;
                pos = i;
                while (pos > 0 && layer[pos].score > layer[pos - 1].score) {
                    t26_path_t swap = layer[pos];
                    layer[pos] = layer[pos - 1];
                    layer[pos - 1] = swap;
                    --pos;
                }
            }
            return;
        }
    }
    if (*count < limit) pos = (*count)++;
    else {
        if (!(candidate->score > layer[limit - 1].score)) return;
        pos = limit - 1;
    }
    layer[pos] = *candidate;
    while (pos > 0 && layer[pos].score > layer[pos - 1].score) {
        t26_path_t swap = layer[pos];
        layer[pos] = layer[pos - 1];
        layer[pos - 1] = swap;
        --pos;
    }
}

static int t26_make_candidate(const t26_path_t *path, t26_candidate_kind_t kind, int distance,
                              double score, t26_candidate_t *out) {
    size_t text_len = strlen(path->text);
    size_t pinyin_len = strlen(path->pinyin);
    size_t keys_len = strlen(path->keys);
    size_t initials_len = strlen(path->initials);
    if (text_len == 0u || text_len >= T26_TEXT_CAP || pinyin_len >= T26_PINYIN_CAP ||
        keys_len == 0u || keys_len >= T26_KEYS_CAP || initials_len >= T26_INITIALS_CAP) return -1;
    memset(out, 0, sizeof(*out));
    memcpy(out->text, path->text, text_len + 1u);
    memcpy(out->pinyin, path->pinyin, pinyin_len + 1u);
    memcpy(out->keys, path->keys, keys_len + 1u);
    memcpy(out->initials, path->initials, initials_len + 1u);
    out->kind = kind;
    out->correction_distance = distance;
    out->abbreviated = path->abbreviated ? 1 : 0;
    out->score = score;
    return 0;
}

static t26_error_t t26_search_core(const t26_engine_t *engine, const char *letters, size_t n,
                                   uint64_t boundaries, int beam_limit, bool allow_completion,
                                   bool allow_abbreviation, t26_cand_vec_t *vec) {
    t26_path_t *layers = NULL;
    int *counts = NULL;
    size_t p;
    t26_error_t result = T26_ERR_NO_MEMORY;

    layers = (t26_path_t *)calloc((n + 1u) * (size_t)beam_limit, sizeof(*layers));
    counts = (int *)calloc(n + 1u, sizeof(*counts));
    if (layers == NULL || counts == NULL) goto cleanup;
    counts[0] = 1;
    layers[0].score = 0.0;

    for (p = 0; p < n; ++p) {
        t26_path_t *layer_p = layers + p * (size_t)beam_limit;
        int layer_count = counts[p];
        int hyp_index;
        for (hyp_index = 0; hyp_index < layer_count; ++hyp_index) {
            const t26_path_t *hyp = &layer_p[hyp_index];
            int32_t node = 0;
            bool suffix_alive = true;
            size_t q;
            for (q = p; q < n; ++q) {
                int child_index = letters[q] - 'a';
                int32_t child;
                const t26_node_t *node_ptr;
                uint16_t e;
                if (child_index < 0 || child_index > 25) { result = T26_ERR_INTERNAL; goto cleanup; }
                child = engine->nodes[node].child[child_index];
                if (child < 0) { suffix_alive = false; break; }
                node = child;
                node_ptr = &engine->nodes[node];
                for (e = 0; e < node_ptr->exact_count; ++e) {
                    int32_t form_id = engine->exact_pool[(size_t)node_ptr->exact_start + e];
                    const t26_form_t *form = &engine->forms[form_id];
                    t26_path_t appended;
                    double score;
                    if (!allow_abbreviation && form->abbreviated) continue;
                    if ((size_t)form->length != q + 1u - p) continue;
                    if (!t26_boundaries_fit(boundaries, p, (size_t)form->length, form->boundary_mask)) continue;
                    memset(&appended, 0, sizeof(appended));
                    if (t26_append_form(hyp, engine, form_id, &appended) != 0) continue;
                    appended.score = hyp->score + form->exact_score;
                    if (q + 1u == n) {
                        t26_candidate_t candidate;
                        score = appended.score + t26_context_bonus(engine, appended.text);
                        if (t26_make_candidate(&appended, T26_CAND_EXACT, 0, score, &candidate) == 0) {
                            if (t26_vec_add(vec, &candidate) != 0) goto cleanup;
                        }
                    } else {
                        t26_path_t *next_layer = layers + (q + 1u) * (size_t)beam_limit;
                        t26_beam_insert(next_layer, &counts[q + 1u], beam_limit, &appended);
                    }
                }
            }
            if (allow_completion && suffix_alive) {
                size_t remaining = n - p;
                const t26_node_t *node_ptr = &engine->nodes[node];
                uint16_t k;
                for (k = 0; k < node_ptr->subtree_count; ++k) {
                    int32_t form_id = engine->subtree_pool[(size_t)node_ptr->subtree_start + k];
                    const t26_form_t *form = &engine->forms[form_id];
                    t26_path_t appended;
                    size_t missing;
                    size_t completed_syllables;
                    size_t missing_syllables;
                    double penalty;
                    double score;
                    t26_candidate_t candidate;
                    if ((size_t)form->length <= remaining) continue;
                    if (!allow_abbreviation && form->abbreviated) continue;
                    if (!t26_boundaries_fit(boundaries, p, remaining, form->boundary_mask)) continue;
                    memset(&appended, 0, sizeof(appended));
                    if (t26_append_form(hyp, engine, form_id, &appended) != 0) continue;
                    missing = (size_t)form->length - remaining;
                    /* 已开始的音节数 = 首音节 + 已输入前缀内的音节起始位；
                     * 其余音节完全未输入，按音节数追加罚分，避免长专名补全覆盖完整短词。 */
                    completed_syllables = 1u + (size_t)t26_popcount64(
                        form->boundary_mask & ((UINT64_C(1) << remaining) - UINT64_C(1)));
                    missing_syllables = (size_t)form->syllable_count > completed_syllables
                                            ? (size_t)form->syllable_count - completed_syllables : 0u;
                    penalty = T26_COMPLETION_PENALTY_BASE + T26_COMPLETION_PENALTY_LETTER * (double)missing +
                              T26_COMPLETION_PENALTY_SYLLABLE * (double)missing_syllables;
                    appended.score = hyp->score + form->exact_score - penalty;
                    score = appended.score + t26_context_bonus(engine, appended.text);
                    if (t26_make_candidate(&appended, T26_CAND_COMPLETION, 0, score, &candidate) == 0) {
                        if (t26_vec_add(vec, &candidate) != 0) goto cleanup;
                    }
                }
            }
        }
    }
    result = T26_OK;

cleanup:
    free(layers);
    free(counts);
    return result;
}

static int t26_compare_strings(const void *left, const void *right) {
    return strcmp((const char *)left, (const char *)right);
}

static t26_error_t t26_search_fuzzy(const t26_engine_t *engine, const char *letters, size_t n,
                                    t26_cand_vec_t *vec) {
    const size_t width = T26_MAX_INPUT_LETTERS + 1u;
    size_t cap;
    char (*variants)[T26_MAX_INPUT_LETTERS + 1u] = NULL;
    size_t vcount = 0u, i, unique = 0u;
    t26_cand_vec_t temp = {0};
    t26_error_t result = T26_ERR_NO_MEMORY;
    if (n > T26_FUZZY_MAX_LETTERS) return T26_OK;
    cap = n * 25u + (n > 1u ? n : 0u) + (n < T26_FUZZY_MAX_LETTERS ? (n + 1u) * 26u : 0u);
    if (cap == 0u) return T26_OK;
    variants = (char (*)[T26_MAX_INPUT_LETTERS + 1u])malloc(cap * width);
    if (variants == NULL) return T26_ERR_NO_MEMORY;
    for (i = 0; i < n; ++i) {
        char original = letters[i];
        char replacement;
        for (replacement = 'a'; replacement <= 'z'; ++replacement) {
            if (replacement == original) continue;
            memcpy(variants[vcount], letters, n + 1u);
            variants[vcount][i] = replacement;
            ++vcount;
        }
    }
    if (n > 1u) {
        for (i = 0; i < n; ++i) {
            memcpy(variants[vcount], letters, i);
            memcpy(variants[vcount] + i, letters + i + 1u, n - i);
            ++vcount;
        }
    }
    if (n < T26_FUZZY_MAX_LETTERS) {
        for (i = 0; i <= n; ++i) {
            char extra;
            for (extra = 'a'; extra <= 'z'; ++extra) {
                memcpy(variants[vcount], letters, i);
                variants[vcount][i] = extra;
                memcpy(variants[vcount] + i + 1u, letters + i, n - i + 1u);
                ++vcount;
            }
        }
    }
    qsort(variants, vcount, width, t26_compare_strings);
    for (i = 0; i < vcount; ++i) {
        if (unique == 0u || strcmp(variants[i], variants[unique - 1u]) != 0) {
            if (unique != i) memcpy(variants[unique], variants[i], width);
            ++unique;
        }
    }
    for (i = 0; i < unique; ++i) {
        size_t k;
        t26_error_t err;
        t26_vec_clear(&temp);
        err = t26_search_core(engine, variants[i], strlen(variants[i]), UINT64_C(0),
                              T26_FUZZY_BEAM_WIDTH, false, false, &temp);
        if (err != T26_OK) { result = err; goto cleanup; }
        for (k = 0; k < temp.count; ++k) {
            t26_candidate_t candidate = temp.items[k];
            if (candidate.kind != T26_CAND_EXACT) continue;
            candidate.kind = T26_CAND_FUZZY;
            candidate.correction_distance = 1;
            candidate.score -= T26_FUZZY_SCORE_PENALTY;
            if (t26_vec_add(vec, &candidate) != 0) { result = T26_ERR_NO_MEMORY; goto cleanup; }
        }
    }
    result = T26_OK;
cleanup:
    t26_vec_dispose(&temp);
    free(variants);
    return result;
}

static int t26_add_prediction(t26_cand_vec_t *vec, const t26_engine_t *engine, const char *text,
                              double score) {
    t26_path_t path;
    t26_candidate_t candidate;
    const t26_entry_t *entry = t26_find_best_text(engine, text);
    if (entry == NULL) return 0;
    memset(&path, 0, sizeof(path));
    memcpy(path.text, entry->text, entry->text_bytes + 1u);
    memcpy(path.pinyin, entry->pinyin, strlen(entry->pinyin) + 1u);
    memcpy(path.keys, entry->code, entry->code_len + 1u);
    memcpy(path.initials, entry->initials, strlen(entry->initials) + 1u);
    path.score = entry->base_score;
    if (t26_make_candidate(&path, T26_CAND_PREDICTION, 0, score, &candidate) != 0) return 0;
    return t26_vec_add(vec, &candidate);
}

static int t26_build_predictions(const t26_engine_t *engine, t26_cand_vec_t *vec) {
    size_t r, i;
    int k;
    if (engine->last_word[0] != '\0') {
        for (r = 0; T26_NEXT_RULES[r].prev != NULL; ++r) {
            if (strcmp(T26_NEXT_RULES[r].prev, engine->last_word) != 0) continue;
            for (k = 0; k < 4; ++k) {
                if (T26_NEXT_RULES[r].next[k] != NULL &&
                    t26_add_prediction(vec, engine, T26_NEXT_RULES[r].next[k],
                                       1000.0 - (double)k * 2.0) != 0) return -1;
            }
            break;
        }
        for (i = 0; i < engine->user_pair_count; ++i) {
            const t26_user_pair_t *pair = &engine->user_pairs[i];
            if (strcmp(pair->prev, engine->last_word) == 0 &&
                t26_add_prediction(vec, engine, pair->next,
                                   1200.0 + 10.0 * log1p((double)pair->count)) != 0) return -1;
        }
        for (i = 0; i < engine->user_word_count; ++i) {
            if (t26_add_prediction(vec, engine, engine->user_words[i].text,
                                   800.0 + 2.0 * engine->user_words[i].boost) != 0) return -1;
        }
        for (i = 0; i < sizeof(T26_STARTERS) / sizeof(T26_STARTERS[0]); ++i) {
            if (t26_add_prediction(vec, engine, T26_STARTERS[i], 700.0 - (double)i * 2.0) != 0) return -1;
        }
    } else {
        for (i = 0; i < engine->user_word_count; ++i) {
            if (t26_add_prediction(vec, engine, engine->user_words[i].text,
                                   1000.0 + 2.0 * engine->user_words[i].boost) != 0) return -1;
        }
        for (i = 0; i < sizeof(T26_STARTERS) / sizeof(T26_STARTERS[0]); ++i) {
            if (t26_add_prediction(vec, engine, T26_STARTERS[i], 700.0 - (double)i * 2.0) != 0) return -1;
        }
    }
    return 0;
}

static t26_error_t t26_parse_options(const t26_query_options_t *options, uint32_t *flags,
                                     int *max_candidates, int *beam_width, int *fuzzy_min_exact) {
    *flags = 0u;
    *max_candidates = T26_DEFAULT_MAX_CANDIDATES;
    *beam_width = T26_DEFAULT_BEAM_WIDTH;
    *fuzzy_min_exact = T26_DEFAULT_FUZZY_MIN_EXACT;
    if (options == NULL) return T26_OK;
    if (options->struct_size != 0u && options->struct_size != (uint32_t)sizeof(t26_query_options_t)) {
        return T26_ERR_INVALID_ARGUMENT;
    }
    if ((options->flags & ~(uint32_t)T26_KNOWN_FLAGS) != 0u) return T26_ERR_INVALID_ARGUMENT;
    *flags = options->flags;
    if (options->max_candidates > 0) {
        *max_candidates = options->max_candidates > T26_MAX_CANDIDATES
                              ? T26_MAX_CANDIDATES : options->max_candidates;
    }
    if (options->beam_width > 0) {
        *beam_width = options->beam_width;
        if (*beam_width < 4) *beam_width = 4;
        if (*beam_width > 64) *beam_width = 64;
    }
    if (options->fuzzy_min_exact >= 0) *fuzzy_min_exact = options->fuzzy_min_exact;
    return T26_OK;
}

static t26_error_t t26_parse_input(const char *input, char *letters, size_t *length_out,
                                   uint64_t *boundaries_out) {
    size_t n = 0u, i;
    uint64_t boundaries = UINT64_C(0);
    int pending_separator = 0;
    for (i = 0; input[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)input[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        if (c >= 'a' && c <= 'z') {
            if (n >= T26_MAX_INPUT_LETTERS) return T26_ERR_INPUT_TOO_LONG;
            if (pending_separator && n > 0u) boundaries |= (UINT64_C(1) << n);
            letters[n++] = (char)c;
            pending_separator = 0;
        } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\'') {
            if (n > 0u) pending_separator = 1;
        } else {
            return T26_ERR_INVALID_LETTER;
        }
    }
    letters[n] = '\0';
    *length_out = n;
    *boundaries_out = boundaries;
    return T26_OK;
}

t26_engine_t *t26_create(void) {
    t26_engine_t *engine = (t26_engine_t *)calloc(1u, sizeof(*engine));
    if (engine == NULL) return NULL;
    if (t26_build_lexicon(engine) != 0) {
        t26_free_user_model(engine);
        free(engine);
        return NULL;
    }
    return engine;
}

void t26_destroy(t26_engine_t *engine) {
    if (engine == NULL) return;
    t26_free_lexicon(engine);
    t26_free_user_model(engine);
    free(engine);
}

t26_error_t t26_query(const t26_engine_t *engine, const char *input,
                      const t26_query_options_t *options, t26_candidates_t *out) {
    char letters[T26_MAX_INPUT_LETTERS + 1u];
    size_t n = 0u;
    uint64_t boundaries = UINT64_C(0);
    uint32_t flags;
    int max_candidates, beam_width, fuzzy_min_exact;
    t26_cand_vec_t vec = {0};
    t26_error_t err;
    size_t exact_count = 0u, i_exact, threshold, result_count;
    double best_exact_score = -HUGE_VAL;
    double best_full_exact_score = -HUGE_VAL;
    const t26_candidate_t **ordered = NULL;

    if (out != NULL) memset(out, 0, sizeof(*out));
    if (engine == NULL || input == NULL || out == NULL) return T26_ERR_INVALID_ARGUMENT;
    err = t26_parse_options(options, &flags, &max_candidates, &beam_width, &fuzzy_min_exact);
    if (err != T26_OK) return err;
    err = t26_parse_input(input, letters, &n, &boundaries);
    if (err != T26_OK) return err;

    if (n == 0u) {
        if ((flags & T26_QUERY_NO_PREDICTION) != 0u) return T26_OK;
        if (t26_build_predictions(engine, &vec) != 0) {
            t26_vec_dispose(&vec);
            return T26_ERR_NO_MEMORY;
        }
    } else {
        err = t26_search_core(engine, letters, n, boundaries, beam_width,
                              (flags & T26_QUERY_NO_COMPLETION) == 0u,
                              (flags & T26_QUERY_NO_ABBREVIATION) == 0u, &vec);
        if (err != T26_OK) { t26_vec_dispose(&vec); return err; }
        for (i_exact = 0; i_exact < vec.count; ++i_exact) {
            if (vec.items[i_exact].kind == T26_CAND_EXACT) {
                ++exact_count;
                if (vec.items[i_exact].score > best_exact_score) best_exact_score = vec.items[i_exact].score;
                if (!vec.items[i_exact].abbreviated &&
                    vec.items[i_exact].score > best_full_exact_score) {
                    best_full_exact_score = vec.items[i_exact].score;
                }
            }
        }
        threshold = fuzzy_min_exact <= 0 ? 1u : (size_t)fuzzy_min_exact;
        if ((flags & T26_QUERY_NO_FUZZY) == 0u &&
            ((flags & T26_QUERY_FORCE_FUZZY) != 0u ||
             (vec.count == 0u) ||
             (exact_count > 0u &&
              best_exact_score < T26_FUZZY_CONFIDENT_EXACT_SCORE &&
              best_full_exact_score < T26_FUZZY_FULL_EXACT_FLOOR &&
              (exact_count < threshold || best_exact_score < T26_FUZZY_VERY_WEAK_SCORE)))) {
            err = t26_search_fuzzy(engine, letters, n, &vec);
            if (err != T26_OK) { t26_vec_dispose(&vec); return err; }
        }
    }

    if (vec.count > 0u) {
        size_t j;
        ordered = (const t26_candidate_t **)malloc(vec.count * sizeof(*ordered));
        if (ordered == NULL) { t26_vec_dispose(&vec); return T26_ERR_NO_MEMORY; }
        for (j = 0; j < vec.count; ++j) ordered[j] = &vec.items[j];
        qsort(ordered, vec.count, sizeof(*ordered), t26_compare_candidate_ptrs);
    }
    result_count = vec.count < (size_t)max_candidates ? vec.count : (size_t)max_candidates;
    if (result_count > 0u) {
        size_t j;
        out->items = (t26_candidate_t *)malloc(result_count * sizeof(*out->items));
        if (out->items == NULL) { free(ordered); t26_vec_dispose(&vec); return T26_ERR_NO_MEMORY; }
        for (j = 0; j < result_count; ++j) memcpy(&out->items[j], ordered[j], sizeof(*out->items));
        out->count = result_count;
        out->capacity = result_count;
    }
    free(ordered);
    t26_vec_dispose(&vec);
    return T26_OK;
}

t26_error_t t26_predict(const t26_engine_t *engine, t26_candidates_t *out) {
    return t26_query(engine, "", NULL, out);
}

void t26_candidates_free(t26_candidates_t *candidates) {
    if (candidates == NULL) return;
    free(candidates->items);
    memset(candidates, 0, sizeof(*candidates));
}

t26_error_t t26_commit(t26_engine_t *engine, const char *text) {
    size_t len, i;
    int word_index = -1, pair_index = -1, has_prev;
    if (engine == NULL || text == NULL) return T26_ERR_INVALID_ARGUMENT;
    len = strlen(text);
    if (len == 0u || len >= T26_TEXT_CAP) return T26_ERR_INVALID_ARGUMENT;
    has_prev = engine->last_word[0] != '\0';
    for (i = 0; i < engine->user_word_count; ++i) {
        if (strcmp(engine->user_words[i].text, text) == 0) { word_index = (int)i; break; }
    }
    if (word_index < 0 && engine->user_word_count == engine->user_word_cap &&
        engine->user_word_cap < T26_MAX_USER_WORDS) {
        size_t new_cap = engine->user_word_cap == 0u ? 16u : engine->user_word_cap * 2u;
        t26_user_word_t *grown;
        if (new_cap > T26_MAX_USER_WORDS) new_cap = T26_MAX_USER_WORDS;
        grown = (t26_user_word_t *)realloc(engine->user_words, new_cap * sizeof(*grown));
        if (grown == NULL) return T26_ERR_NO_MEMORY;
        engine->user_words = grown; engine->user_word_cap = new_cap;
    }
    if (has_prev) {
        for (i = 0; i < engine->user_pair_count; ++i) {
            if (strcmp(engine->user_pairs[i].prev, engine->last_word) == 0 &&
                strcmp(engine->user_pairs[i].next, text) == 0) { pair_index = (int)i; break; }
        }
        if (pair_index < 0 && engine->user_pair_count == engine->user_pair_cap &&
            engine->user_pair_cap < T26_MAX_USER_BIGRAMS) {
            size_t new_cap = engine->user_pair_cap == 0u ? 16u : engine->user_pair_cap * 2u;
            t26_user_pair_t *grown;
            if (new_cap > T26_MAX_USER_BIGRAMS) new_cap = T26_MAX_USER_BIGRAMS;
            grown = (t26_user_pair_t *)realloc(engine->user_pairs, new_cap * sizeof(*grown));
            if (grown == NULL) return T26_ERR_NO_MEMORY;
            engine->user_pairs = grown; engine->user_pair_cap = new_cap;
        }
    }
    if (word_index >= 0) {
        double boosted = engine->user_words[word_index].boost + T26_UNIGRAM_BOOST_STEP;
        engine->user_words[word_index].boost = boosted > T26_UNIGRAM_BOOST_MAX ? T26_UNIGRAM_BOOST_MAX : boosted;
    } else if (engine->user_word_count < engine->user_word_cap) {
        t26_user_word_t *word = &engine->user_words[engine->user_word_count++];
        memcpy(word->text, text, len + 1u);
        word->boost = T26_UNIGRAM_BOOST_STEP;
    } else if (engine->user_word_count > 0u) {
        size_t min_index = 0u;
        for (i = 1; i < engine->user_word_count; ++i) {
            if (engine->user_words[i].boost < engine->user_words[min_index].boost) min_index = i;
        }
        if (engine->user_words[min_index].boost < T26_UNIGRAM_BOOST_STEP) {
            t26_user_word_t *word = &engine->user_words[min_index];
            memcpy(word->text, text, len + 1u);
            word->boost = T26_UNIGRAM_BOOST_STEP;
        }
    }
    if (has_prev) {
        if (pair_index >= 0) {
            if (engine->user_pairs[pair_index].count < UINT32_MAX) ++engine->user_pairs[pair_index].count;
        } else if (engine->user_pair_count < engine->user_pair_cap) {
            t26_user_pair_t *pair = &engine->user_pairs[engine->user_pair_count++];
            memcpy(pair->prev, engine->last_word, strlen(engine->last_word) + 1u);
            memcpy(pair->next, text, len + 1u);
            pair->count = 1u;
        } else if (engine->user_pair_count > 0u) {
            size_t min_index = 0u;
            for (i = 1; i < engine->user_pair_count; ++i) {
                if (engine->user_pairs[i].count < engine->user_pairs[min_index].count) min_index = i;
            }
            if (engine->user_pairs[min_index].count <= 1u) {
                t26_user_pair_t *pair = &engine->user_pairs[min_index];
                memcpy(pair->prev, engine->last_word, strlen(engine->last_word) + 1u);
                memcpy(pair->next, text, len + 1u);
                pair->count = 1u;
            }
        }
    }
    memcpy(engine->last_word, text, len + 1u);
    return T26_OK;
}

t26_error_t t26_reset_context(t26_engine_t *engine) {
    if (engine == NULL) return T26_ERR_INVALID_ARGUMENT;
    engine->last_word[0] = '\0';
    return T26_OK;
}

t26_error_t t26_clear_user_model(t26_engine_t *engine) {
    if (engine == NULL) return T26_ERR_INVALID_ARGUMENT;
    t26_free_user_model(engine);
    return T26_OK;
}

t26_error_t t26_get_stats(const t26_engine_t *engine, t26_stats_t *out) {
    size_t i;
    if (engine == NULL || out == NULL) return T26_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    out->entries = engine->entry_count;
    out->forms = engine->form_count;
    out->trie_nodes = engine->node_count;
    for (i = 0; i < engine->entry_count; ++i) {
        if (engine->entries[i].word_chars == 1u) ++out->characters;
        else ++out->words;
    }
    out->user_words = engine->user_word_count;
    out->user_bigrams = engine->user_pair_count;
    return T26_OK;
}
