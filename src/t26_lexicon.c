#include "t26_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lexicon_embed.inc"

#define T26_EXACT_PER_NODE 64u
#define T26_SUBTREE_PER_NODE 32u
#define T26_WEIGHT_EPSILON 1e-18
#define T26_MAX_SYLLABLES 8u
#define T26_MAX_LOCAL_FORMS 256u
#define T26_SYLLABLE_CAP 16u

static char *t26_dup_n(const char *s, size_t n) {
    char *copy = (char *)malloc(n + 1u);
    if (copy == NULL) return NULL;
    memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static uint8_t t26_utf8_chars(const char *s, size_t n) {
    size_t i;
    size_t count = 0;
    for (i = 0; i < n; ++i) {
        if (((unsigned char)s[i] & 0xC0u) != 0x80u) ++count;
    }
    return (uint8_t)count;
}

static int32_t t26_node_add(t26_engine_t *engine) {
    t26_node_t *node;
    int child;
    if (engine->node_count == engine->node_cap) {
        size_t new_cap = engine->node_cap == 0u ? 4096u : engine->node_cap * 2u;
        t26_node_t *grown;
        if (new_cap > (size_t)INT32_MAX) return -1;
        grown = (t26_node_t *)realloc(engine->nodes, new_cap * sizeof(*grown));
        if (grown == NULL) return -1;
        engine->nodes = grown;
        engine->node_cap = new_cap;
    }
    node = &engine->nodes[engine->node_count];
    for (child = 0; child < 26; ++child) node->child[child] = -1;
    node->exact_start = 0;
    node->subtree_start = 0;
    node->exact_count = 0;
    node->subtree_count = 0;
    return (int32_t)engine->node_count++;
}

static int t26_entry_append(t26_engine_t *engine, const char *text, size_t text_len,
                            const char *pinyin, size_t pinyin_len,
                            const char *code, const char *initials,
                            uint8_t syllable_count, double weight) {
    t26_entry_t *entry;
    size_t code_len = strlen(code);
    if (engine->entry_count == engine->entry_cap) {
        size_t new_cap = engine->entry_cap == 0u ? 4096u : engine->entry_cap * 2u;
        t26_entry_t *grown = (t26_entry_t *)realloc(engine->entries, new_cap * sizeof(*grown));
        if (grown == NULL) return -1;
        engine->entries = grown;
        engine->entry_cap = new_cap;
    }
    entry = &engine->entries[engine->entry_count];
    memset(entry, 0, sizeof(*entry));
    entry->text = t26_dup_n(text, text_len);
    entry->pinyin = t26_dup_n(pinyin, pinyin_len);
    entry->code = t26_dup_n(code, code_len);
    entry->initials = t26_dup_n(initials, strlen(initials));
    if (entry->text == NULL || entry->pinyin == NULL || entry->code == NULL || entry->initials == NULL) {
        free(entry->text); free(entry->pinyin); free(entry->code); free(entry->initials);
        return -1;
    }
    entry->text_bytes = (uint8_t)text_len;
    entry->word_chars = t26_utf8_chars(text, text_len);
    entry->code_len = (uint8_t)code_len;
    entry->syllable_count = syllable_count;
    entry->weight = weight;
    entry->base_score = log(weight + T26_WEIGHT_EPSILON);
    ++engine->entry_count;
    return 0;
}

static int t26_form_append(t26_engine_t *engine, const t26_form_t *form) {
    if (engine->form_count == engine->form_cap) {
        size_t new_cap = engine->form_cap == 0u ? 8192u : engine->form_cap * 2u;
        t26_form_t *grown = (t26_form_t *)realloc(engine->forms, new_cap * sizeof(*grown));
        if (grown == NULL) return -1;
        engine->forms = grown;
        engine->form_cap = new_cap;
    }
    engine->forms[engine->form_count++] = *form;
    return 0;
}

static void t26_form_set_scores(t26_form_t *form, double base_score) {
    form->exact_score = base_score - (form->abbreviated ? T26_ABBREV_PENALTY : 0.0);
    form->completion_rank = form->exact_score - T26_COMPLETION_PENALTY_LETTER * (double)form->length;
}

/* 为一条词条递归生成 2^syllables 个全拼/简拼/混拼形态（单字母音节自动去重）。 */
static int t26_gen_forms_rec(t26_engine_t *engine, uint32_t token_id, double base_score,
                             char syllables[][T26_SYLLABLE_CAP], const uint8_t *syl_len,
                             int syl_count, int index, char *buffer, size_t pos,
                             uint64_t mask, int abbreviated, t26_form_t *local, size_t *local_count) {
    size_t i;
    uint64_t next_mask = mask;
    int len;
    if (index == syl_count) {
        for (i = 0; i < *local_count; ++i) {
            if (strcmp(local[i].letters, buffer) == 0) {
                if (!abbreviated && local[i].abbreviated) {
                    local[i].abbreviated = 0;
                    t26_form_set_scores(&local[i], base_score);
                }
                return 0;
            }
        }
        if (*local_count >= T26_MAX_LOCAL_FORMS) return -1;
        memset(&local[*local_count], 0, sizeof(local[*local_count]));
        strcpy(local[*local_count].letters, buffer);
        local[*local_count].boundary_mask = mask;
        local[*local_count].token_id = token_id;
        local[*local_count].length = (uint8_t)pos;
        local[*local_count].abbreviated = (uint8_t)(abbreviated ? 1 : 0);
        local[*local_count].syllable_count = (uint8_t)syl_count;
        t26_form_set_scores(&local[*local_count], base_score);
        ++(*local_count);
        return 0;
    }
    len = (int)syl_len[index];
    if (index > 0) {
        if (pos >= 64u) return -1;
        next_mask |= (UINT64_C(1) << pos);
    }
    if (pos + (size_t)len >= T26_MAX_FORM_LETTERS) return -1;
    memcpy(buffer + pos, syllables[index], (size_t)len);
    buffer[pos + (size_t)len] = '\0';
    if (t26_gen_forms_rec(engine, token_id, base_score, syllables, syl_len, syl_count, index + 1,
                          buffer, pos + (size_t)len, next_mask, abbreviated, local, local_count) != 0) {
        return -1;
    }
    if (len > 1) {
        buffer[pos] = syllables[index][0];
        buffer[pos + 1u] = '\0';
        if (t26_gen_forms_rec(engine, token_id, base_score, syllables, syl_len, syl_count, index + 1,
                              buffer, pos + 1u, next_mask, 1, local, local_count) != 0) {
            return -1;
        }
    }
    return 0;
}

static int t26_generate_forms(t26_engine_t *engine, uint32_t token_id,
                              char syllables[][T26_SYLLABLE_CAP], const uint8_t *syl_len,
                              int syl_count, double base_score) {
    t26_form_t local[T26_MAX_LOCAL_FORMS];
    char buffer[T26_MAX_FORM_LETTERS];
    size_t local_count = 0;
    size_t i;
    buffer[0] = '\0';
    if (t26_gen_forms_rec(engine, token_id, base_score, syllables, syl_len, syl_count, 0,
                          buffer, 0u, UINT64_C(0), 0, local, &local_count) != 0) {
        return -1;
    }
    for (i = 0; i < local_count; ++i) {
        if (t26_form_append(engine, &local[i]) != 0) return -1;
    }
    return 0;
}

/** 解析内嵌 TSV：text<TAB>pinyin<TAB>weight，并生成词条的全部形态。 */
static int t26_parse_entries(t26_engine_t *engine) {
    size_t line_index;
    for (line_index = 0; PY9_LEXICON_LINES[line_index] != NULL; ++line_index) {
        const char *cursor = PY9_LEXICON_LINES[line_index];
        const char *line_end = strchr(cursor, '\n');
        const char *tab1, *tab2;
        char number[64];
        char *endptr = NULL;
        double weight;
        size_t text_len, pinyin_len, weight_len, i;
        char code[T26_MAX_FORM_LETTERS];
        char initials[T26_SYLLABLE_CAP];
        char syllables[T26_MAX_SYLLABLES][T26_SYLLABLE_CAP];
        uint8_t syl_len[T26_MAX_SYLLABLES];
        int syl_count = 0;
        int in_syllable = 0;
        size_t code_len = 0;
        uint32_t token_id;
        if (line_end == NULL) line_end = cursor + strlen(cursor);
        if (line_end == cursor) continue;
        tab1 = memchr(cursor, '\t', (size_t)(line_end - cursor));
        if (tab1 == NULL) return -1;
        tab2 = memchr(tab1 + 1, '\t', (size_t)(line_end - tab1 - 1));
        if (tab2 == NULL) return -1;
        text_len = (size_t)(tab1 - cursor);
        pinyin_len = (size_t)(tab2 - tab1 - 1);
        weight_len = (size_t)(line_end - tab2 - 1);
        if (text_len == 0u || text_len >= T26_TEXT_CAP || pinyin_len == 0u ||
            pinyin_len >= T26_PINYIN_CAP || weight_len == 0u || weight_len >= sizeof(number)) return -1;
        if (memchr(tab2 + 1, '\t', weight_len) != NULL) return -1;
        memcpy(number, tab2 + 1, weight_len);
        number[weight_len] = '\0';
        weight = strtod(number, &endptr);
        if (endptr == number || *endptr != '\0' || !isfinite(weight) || weight <= 0.0) return -1;

        for (i = 0; i < pinyin_len; ++i) {
            char c = tab1[1 + i];
            if (c == ' ') {
                if (!in_syllable) return -1;
                in_syllable = 0;
                continue;
            }
            if (c < 'a' || c > 'z') return -1;
            if (!in_syllable) {
                if (syl_count >= (int)T26_MAX_SYLLABLES) return -1;
                if (syl_count > 0 && code_len >= 64u) return -1;
                initials[syl_count] = c;
                syllables[syl_count][0] = c;
                syl_len[syl_count] = 1u;
                in_syllable = 1;
                ++syl_count;
                if (code_len + 1u >= sizeof(code)) return -1;
                code[code_len++] = c;
            } else {
                int sl = syl_len[syl_count - 1];
                if (sl + 1 >= (int)T26_SYLLABLE_CAP) return -1;
                syllables[syl_count - 1][sl] = c;
                syl_len[syl_count - 1] = (uint8_t)(sl + 1);
                if (code_len + 1u >= sizeof(code)) return -1;
                code[code_len++] = c;
            }
        }
        if (!in_syllable || syl_count == 0) return -1;
        code[code_len] = '\0';
        initials[syl_count] = '\0';
        for (i = 0; i < (size_t)syl_count; ++i) syllables[i][syl_len[i]] = '\0';
        if (t26_entry_append(engine, cursor, text_len, tab1 + 1, pinyin_len, code, initials,
                             (uint8_t)syl_count, weight) != 0) return -1;
        token_id = (uint32_t)(engine->entry_count - 1u);
        if (t26_generate_forms(engine, token_id, syllables, syl_len, syl_count,
                               engine->entries[token_id].base_score) != 0) return -1;
    }
    return engine->entry_count > 0u && engine->form_count > 0u ? 0 : -1;
}

static bool t26_form_before(const t26_engine_t *engine, int32_t a, int32_t b, bool use_rank) {
    const t26_form_t *fa = &engine->forms[a];
    const t26_form_t *fb = &engine->forms[b];
    double sa = use_rank ? fa->completion_rank : fa->exact_score;
    double sb = use_rank ? fb->completion_rank : fb->exact_score;
    if (sa != sb) return sa > sb;
    if (fa->length != fb->length) return fa->length < fb->length;
    {
        int cmp = strcmp(engine->entries[fa->token_id].text, engine->entries[fb->token_id].text);
        if (cmp != 0) return cmp < 0;
    }
    return a < b;
}

static void t26_sort_form_ids(const t26_engine_t *engine, int32_t *ids, size_t count, bool use_rank) {
    size_t i;
    for (i = 1; i < count; ++i) {
        int32_t id = ids[i];
        size_t j = i;
        while (j > 0 && t26_form_before(engine, id, ids[j - 1u], use_rank)) {
            ids[j] = ids[j - 1u];
            --j;
        }
        ids[j] = id;
    }
}

static void t26_subtree_insert(const t26_engine_t *engine, int32_t *ids, size_t *count,
                               size_t limit, int32_t id) {
    size_t i;
    size_t pos;
    for (i = 0; i < *count; ++i) {
        if (ids[i] == id) return;
    }
    if (*count == limit && !t26_form_before(engine, id, ids[limit - 1u], true)) return;
    if (*count < limit) ++(*count);
    pos = *count - 1u;
    while (pos > 0u && t26_form_before(engine, id, ids[pos - 1u], true)) {
        ids[pos] = ids[pos - 1u];
        --pos;
    }
    ids[pos] = id;
}

static int t26_build_indexes(t26_engine_t *engine) {
    int32_t *end_nodes = NULL;
    int32_t *exact_counts = NULL;
    int32_t *cursor = NULL;
    int32_t *subtree_tmp = NULL;
    uint16_t *subtree_counts = NULL;
    size_t total_exact = 0u;
    size_t total_subtree = 0u;
    size_t i;
    int result = -1;

    if (engine->node_count > (size_t)INT32_MAX || engine->form_count > (size_t)INT32_MAX) return -1;
    end_nodes = (int32_t *)malloc(engine->form_count * sizeof(*end_nodes));
    if (end_nodes == NULL) goto cleanup;
    for (i = 0; i < engine->form_count; ++i) {
        const char *letters = engine->forms[i].letters;
        int32_t node = 0;
        size_t k;
        for (k = 0; letters[k] != '\0'; ++k) {
            int child_index = letters[k] - 'a';
            int32_t child;
            if (child_index < 0 || child_index > 25) goto cleanup;
            child = engine->nodes[node].child[child_index];
            if (child < 0) {
                child = t26_node_add(engine);
                if (child < 0) goto cleanup;
                engine->nodes[node].child[child_index] = child;
            }
            node = child;
        }
        end_nodes[i] = node;
    }

    exact_counts = (int32_t *)calloc(engine->node_count, sizeof(*exact_counts));
    cursor = (int32_t *)malloc(engine->node_count * sizeof(*cursor));
    if (exact_counts == NULL || cursor == NULL) goto cleanup;
    for (i = 0; i < engine->form_count; ++i) ++exact_counts[end_nodes[i]];
    for (i = 0; i < engine->node_count; ++i) {
        size_t c = (size_t)exact_counts[i];
        if (total_exact + c > (size_t)INT32_MAX) goto cleanup;
        engine->nodes[i].exact_start = (int32_t)total_exact;
        cursor[i] = (int32_t)total_exact;
        total_exact += c;
    }
    engine->exact_pool = (int32_t *)malloc(total_exact * sizeof(*engine->exact_pool));
    if (engine->exact_pool == NULL) goto cleanup;
    engine->exact_pool_count = total_exact;
    for (i = 0; i < engine->form_count; ++i) {
        int32_t node = end_nodes[i];
        engine->exact_pool[cursor[node]++] = (int32_t)i;
    }
    for (i = 0; i < engine->node_count; ++i) {
        size_t c = (size_t)exact_counts[i];
        t26_node_t *node = &engine->nodes[i];
        if (c > 1u) t26_sort_form_ids(engine, engine->exact_pool + node->exact_start, c, false);
        node->exact_count = (uint16_t)(c > T26_EXACT_PER_NODE ? T26_EXACT_PER_NODE : c);
    }

    if (engine->node_count > (size_t)INT32_MAX / T26_SUBTREE_PER_NODE) goto cleanup;
    subtree_tmp = (int32_t *)malloc(engine->node_count * T26_SUBTREE_PER_NODE * sizeof(*subtree_tmp));
    subtree_counts = (uint16_t *)calloc(engine->node_count, sizeof(*subtree_counts));
    if (subtree_tmp == NULL || subtree_counts == NULL) goto cleanup;
    for (i = engine->node_count; i-- > 0u;) {
        int32_t chosen[T26_SUBTREE_PER_NODE];
        size_t count = 0u;
        size_t k;
        int child_index;
        const t26_node_t *node = &engine->nodes[i];
        for (k = 0; k < node->exact_count && k < T26_SUBTREE_PER_NODE; ++k) {
            t26_subtree_insert(engine, chosen, &count, T26_SUBTREE_PER_NODE,
                               engine->exact_pool[(size_t)node->exact_start + k]);
        }
        for (child_index = 0; child_index < 26; ++child_index) {
            int32_t child = node->child[child_index];
            if (child < 0) continue;
            for (k = 0; k < subtree_counts[child]; ++k) {
                t26_subtree_insert(engine, chosen, &count, T26_SUBTREE_PER_NODE,
                                   subtree_tmp[(size_t)child * T26_SUBTREE_PER_NODE + k]);
            }
        }
        subtree_counts[i] = (uint16_t)count;
        memcpy(subtree_tmp + (size_t)i * T26_SUBTREE_PER_NODE, chosen, count * sizeof(*chosen));
    }
    for (i = 0; i < engine->node_count; ++i) total_subtree += subtree_counts[i];
    if (total_subtree > (size_t)INT32_MAX) goto cleanup;
    engine->subtree_pool = (int32_t *)malloc(total_subtree * sizeof(*engine->subtree_pool));
    if (engine->subtree_pool == NULL) goto cleanup;
    engine->subtree_pool_count = total_subtree;
    total_subtree = 0u;
    for (i = 0; i < engine->node_count; ++i) {
        size_t c = subtree_counts[i];
        engine->nodes[i].subtree_start = (int32_t)total_subtree;
        engine->nodes[i].subtree_count = (uint16_t)c;
        memcpy(engine->subtree_pool + total_subtree,
               subtree_tmp + i * T26_SUBTREE_PER_NODE, c * sizeof(*subtree_tmp));
        total_subtree += c;
    }
    result = 0;

cleanup:
    free(end_nodes);
    free(exact_counts);
    free(cursor);
    free(subtree_tmp);
    free(subtree_counts);
    return result;
}

int t26_build_lexicon(t26_engine_t *engine) {
    if (t26_node_add(engine) != 0) return -1;
    if (t26_parse_entries(engine) != 0) { t26_free_lexicon(engine); return -1; }
    if (t26_build_indexes(engine) != 0) { t26_free_lexicon(engine); return -1; }
    return 0;
}

void t26_free_lexicon(t26_engine_t *engine) {
    size_t i;
    if (engine == NULL) return;
    if (engine->entries != NULL) {
        for (i = 0; i < engine->entry_count; ++i) {
            free(engine->entries[i].text);
            free(engine->entries[i].pinyin);
            free(engine->entries[i].code);
            free(engine->entries[i].initials);
        }
    }
    free(engine->entries);
    free(engine->forms);
    free(engine->nodes);
    free(engine->exact_pool);
    free(engine->subtree_pool);
    engine->entries = NULL;
    engine->forms = NULL;
    engine->nodes = NULL;
    engine->exact_pool = NULL;
    engine->subtree_pool = NULL;
    engine->entry_count = engine->entry_cap = 0u;
    engine->form_count = engine->form_cap = 0u;
    engine->node_count = engine->node_cap = 0u;
    engine->exact_pool_count = 0u;
    engine->subtree_pool_count = 0u;
}

const t26_entry_t *t26_find_best_text(const t26_engine_t *engine, const char *text) {
    const t26_entry_t *best = NULL;
    size_t i;
    for (i = 0; i < engine->entry_count; ++i) {
        const t26_entry_t *entry = &engine->entries[i];
        if (strcmp(entry->text, text) == 0 &&
            (best == NULL || entry->base_score > best->base_score)) best = entry;
    }
    return best;
}
