#include "pinyin9_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lexicon_embed.inc"

#define PY9_EXACT_PER_NODE 64u
#define PY9_SUBTREE_PER_NODE 32u
#define PY9_WEIGHT_EPSILON 1e-18

static char *py9_dup_n(const char *s, size_t n) {
    char *copy = (char *)malloc(n + 1u);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static uint8_t py9_utf8_chars(const char *s, size_t n) {
    size_t i;
    size_t count = 0;
    for (i = 0; i < n; ++i) {
        if (((unsigned char)s[i] & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return (uint8_t)count;
}

static bool py9_id_before(const py9_entry_t *entries, int32_t a, int32_t b) {
    if (entries[a].base_score != entries[b].base_score) {
        return entries[a].base_score > entries[b].base_score;
    }
    return strcmp(entries[a].text, entries[b].text) < 0;
}

static void py9_sort_ids(py9_entry_t *entries, int32_t *ids, size_t count) {
    size_t i;
    for (i = 1; i < count; ++i) {
        int32_t id = ids[i];
        size_t j = i;
        while (j > 0 && py9_id_before(entries, id, ids[j - 1])) {
            ids[j] = ids[j - 1];
            --j;
        }
        ids[j] = id;
    }
}

static int32_t py9_node_add(pinyin9_t *engine) {
    py9_node_t *node;
    int child;
    if (engine->node_count == engine->node_cap) {
        size_t new_cap = engine->node_cap == 0 ? 1024u : engine->node_cap * 2u;
        py9_node_t *grown;
        if (new_cap > (size_t)INT32_MAX) {
            return -1;
        }
        grown = (py9_node_t *)realloc(engine->nodes, new_cap * sizeof(*grown));
        if (grown == NULL) {
            return -1;
        }
        engine->nodes = grown;
        engine->node_cap = new_cap;
    }
    node = &engine->nodes[engine->node_count];
    for (child = 0; child < 8; ++child) {
        node->child[child] = -1;
    }
    node->exact_start = 0;
    node->subtree_start = 0;
    node->exact_count = 0;
    node->subtree_count = 0;
    return (int32_t)engine->node_count++;
}

static int py9_entry_append(pinyin9_t *engine, const char *text, size_t text_len,
                            const char *pinyin, size_t pinyin_len,
                            const char *digits, size_t digit_len, double weight) {
    py9_entry_t *entry;
    if (engine->entry_count == engine->entry_cap) {
        size_t new_cap = engine->entry_cap == 0 ? 4096u : engine->entry_cap * 2u;
        py9_entry_t *grown = (py9_entry_t *)realloc(engine->entries, new_cap * sizeof(*grown));
        if (grown == NULL) {
            return -1;
        }
        engine->entries = grown;
        engine->entry_cap = new_cap;
    }
    entry = &engine->entries[engine->entry_count];
    memset(entry, 0, sizeof(*entry));
    entry->text = py9_dup_n(text, text_len);
    entry->pinyin = py9_dup_n(pinyin, pinyin_len);
    entry->digits = py9_dup_n(digits, digit_len);
    if (entry->text == NULL || entry->pinyin == NULL || entry->digits == NULL) {
        free(entry->text);
        free(entry->pinyin);
        free(entry->digits);
        return -1;
    }
    entry->text_bytes = (uint8_t)text_len;
    entry->word_chars = py9_utf8_chars(text, text_len);
    entry->digit_len = (uint8_t)digit_len;
    entry->weight = weight;
    entry->base_score = log(weight + PY9_WEIGHT_EPSILON);
    ++engine->entry_count;
    return 0;
}

/** 从内置 TSV 解析词条：text<TAB>pinyin<TAB>weight。 */
static int py9_parse_entries(pinyin9_t *engine) {
    size_t line_index;
    for (line_index = 0; PY9_LEXICON_LINES[line_index] != NULL; ++line_index) {
        const char *cursor = PY9_LEXICON_LINES[line_index];
        const char *line_end = strchr(cursor, '\n');
        const char *tab1;
        const char *tab2;
        char number[64];
        char digits[PY9_DIGITS_CAP];
        char *endptr = NULL;
        double weight;
        size_t text_len, pinyin_len, weight_len, dlen = 0, i;
        if (line_end == NULL) {
            line_end = cursor + strlen(cursor);
        }
        if (line_end == cursor) {
            continue;
        }
        tab1 = memchr(cursor, '\t', (size_t)(line_end - cursor));
        if (tab1 == NULL) {
            return -1;
        }
        tab2 = memchr(tab1 + 1, '\t', (size_t)(line_end - tab1 - 1));
        if (tab2 == NULL) {
            return -1;
        }
        text_len = (size_t)(tab1 - cursor);
        pinyin_len = (size_t)(tab2 - tab1 - 1);
        weight_len = (size_t)(line_end - tab2 - 1);
        if (text_len == 0 || text_len >= PY9_TEXT_CAP || pinyin_len == 0 ||
            pinyin_len >= PY9_PINYIN_CAP || weight_len == 0 || weight_len >= sizeof(number)) {
            return -1;
        }
        if (memchr(tab2 + 1, '\t', weight_len) != NULL) {
            return -1;
        }
        for (i = 0; i < pinyin_len; ++i) {
            char c = tab1[1 + i];
            int digit;
            if (c == ' ') {
                continue;
            }
            digit = pinyin9_letter_to_digit(c);
            if (digit < 2 || digit > 9 || dlen + 1u >= sizeof(digits)) {
                return -1;
            }
            digits[dlen++] = (char)('0' + digit);
        }
        if (dlen == 0) {
            return -1;
        }
        digits[dlen] = '\0';
        memcpy(number, tab2 + 1, weight_len);
        number[weight_len] = '\0';
        weight = strtod(number, &endptr);
        if (endptr == number || *endptr != '\0' || !isfinite(weight) || weight <= 0.0) {
            return -1;
        }
        if (py9_entry_append(engine, cursor, text_len, tab1 + 1, pinyin_len, digits, dlen, weight) != 0) {
            return -1;
        }
    }
    return engine->entry_count > 0 ? 0 : -1;
}

static void py9_subtree_insert(const py9_entry_t *entries, int32_t *ids, size_t *count,
                               size_t limit, int32_t id) {
    size_t i;
    size_t pos;
    for (i = 0; i < *count; ++i) {
        if (ids[i] == id) {
            return;
        }
    }
    if (*count == limit && !py9_id_before(entries, id, ids[limit - 1])) {
        return;
    }
    if (*count < limit) {
        ++(*count);
    }
    pos = *count - 1;
    while (pos > 0 && py9_id_before(entries, id, ids[pos - 1])) {
        ids[pos] = ids[pos - 1];
        --pos;
    }
    ids[pos] = id;
}

static int py9_build_indexes(pinyin9_t *engine) {
    int32_t *end_nodes = NULL;
    int32_t *exact_counts = NULL;
    int32_t *cursor = NULL;
    int32_t *subtree_tmp = NULL;
    uint16_t *subtree_counts = NULL;
    size_t total_exact = 0;
    size_t total_subtree = 0;
    size_t i;
    int result = -1;

    if (engine->node_count > (size_t)INT32_MAX) {
        return -1;
    }
    end_nodes = (int32_t *)malloc(engine->entry_count * sizeof(*end_nodes));
    if (end_nodes == NULL) {
        goto cleanup;
    }
    for (i = 0; i < engine->entry_count; ++i) {
        const char *digits = engine->entries[i].digits;
        int32_t node = 0;
        size_t k;
        for (k = 0; digits[k] != '\0'; ++k) {
            int child_index = digits[k] - '2';
            int32_t child;
            if (child_index < 0 || child_index > 7) {
                goto cleanup;
            }
            child = engine->nodes[node].child[child_index];
            if (child < 0) {
                child = py9_node_add(engine);
                if (child < 0) {
                    goto cleanup;
                }
                engine->nodes[node].child[child_index] = child;
            }
            node = child;
        }
        end_nodes[i] = node;
    }

    exact_counts = (int32_t *)calloc(engine->node_count, sizeof(*exact_counts));
    cursor = (int32_t *)malloc(engine->node_count * sizeof(*cursor));
    if (exact_counts == NULL || cursor == NULL) {
        goto cleanup;
    }
    for (i = 0; i < engine->entry_count; ++i) {
        ++exact_counts[end_nodes[i]];
    }
    for (i = 0; i < engine->node_count; ++i) {
        size_t c = (size_t)exact_counts[i];
        if (total_exact + c > (size_t)INT32_MAX) {
            goto cleanup;
        }
        engine->nodes[i].exact_start = (int32_t)total_exact;
        cursor[i] = (int32_t)total_exact;
        total_exact += c;
    }
    engine->exact_pool = (int32_t *)malloc(total_exact * sizeof(*engine->exact_pool));
    if (engine->exact_pool == NULL) {
        goto cleanup;
    }
    engine->exact_pool_count = total_exact;
    for (i = 0; i < engine->entry_count; ++i) {
        int32_t node = end_nodes[i];
        engine->exact_pool[cursor[node]++] = (int32_t)i;
    }
    for (i = 0; i < engine->node_count; ++i) {
        size_t c = (size_t)exact_counts[i];
        py9_node_t *node = &engine->nodes[i];
        if (c > 1) {
            py9_sort_ids(engine->entries, engine->exact_pool + node->exact_start, c);
        }
        node->exact_count = (uint16_t)(c > PY9_EXACT_PER_NODE ? PY9_EXACT_PER_NODE : c);
    }

    if (engine->node_count > (size_t)INT32_MAX / PY9_SUBTREE_PER_NODE) {
        goto cleanup;
    }
    subtree_tmp = (int32_t *)malloc(engine->node_count * PY9_SUBTREE_PER_NODE * sizeof(*subtree_tmp));
    subtree_counts = (uint16_t *)calloc(engine->node_count, sizeof(*subtree_counts));
    if (subtree_tmp == NULL || subtree_counts == NULL) {
        goto cleanup;
    }
    for (i = engine->node_count; i-- > 0;) {
        int32_t chosen[PY9_SUBTREE_PER_NODE];
        size_t count = 0;
        size_t k;
        int child_index;
        const py9_node_t *node = &engine->nodes[i];
        for (k = 0; k < node->exact_count && k < PY9_SUBTREE_PER_NODE; ++k) {
            py9_subtree_insert(engine->entries, chosen, &count, PY9_SUBTREE_PER_NODE,
                               engine->exact_pool[(size_t)node->exact_start + k]);
        }
        for (child_index = 0; child_index < 8; ++child_index) {
            int32_t child = node->child[child_index];
            if (child < 0) {
                continue;
            }
            for (k = 0; k < subtree_counts[child]; ++k) {
                py9_subtree_insert(engine->entries, chosen, &count, PY9_SUBTREE_PER_NODE,
                                   subtree_tmp[(size_t)child * PY9_SUBTREE_PER_NODE + k]);
            }
        }
        subtree_counts[i] = (uint16_t)count;
        memcpy(subtree_tmp + (size_t)i * PY9_SUBTREE_PER_NODE, chosen, count * sizeof(*chosen));
    }
    for (i = 0; i < engine->node_count; ++i) {
        total_subtree += subtree_counts[i];
    }
    if (total_subtree > (size_t)INT32_MAX) {
        goto cleanup;
    }
    engine->subtree_pool = (int32_t *)malloc(total_subtree * sizeof(*engine->subtree_pool));
    if (engine->subtree_pool == NULL) {
        goto cleanup;
    }
    engine->subtree_pool_count = total_subtree;
    total_subtree = 0;
    for (i = 0; i < engine->node_count; ++i) {
        size_t c = subtree_counts[i];
        engine->nodes[i].subtree_start = (int32_t)total_subtree;
        engine->nodes[i].subtree_count = (uint16_t)c;
        memcpy(engine->subtree_pool + total_subtree,
               subtree_tmp + i * PY9_SUBTREE_PER_NODE, c * sizeof(*subtree_tmp));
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

int py9_build_lexicon(pinyin9_t *engine) {
    if (py9_node_add(engine) != 0) {
        return -1;
    }
    if (py9_parse_entries(engine) != 0) {
        py9_free_lexicon(engine);
        return -1;
    }
    if (py9_build_indexes(engine) != 0) {
        py9_free_lexicon(engine);
        return -1;
    }
    return 0;
}

void py9_free_lexicon(pinyin9_t *engine) {
    size_t i;
    if (engine == NULL) {
        return;
    }
    if (engine->entries != NULL) {
        for (i = 0; i < engine->entry_count; ++i) {
            free(engine->entries[i].text);
            free(engine->entries[i].pinyin);
            free(engine->entries[i].digits);
        }
    }
    free(engine->entries);
    free(engine->nodes);
    free(engine->exact_pool);
    free(engine->subtree_pool);
    engine->entries = NULL;
    engine->nodes = NULL;
    engine->exact_pool = NULL;
    engine->subtree_pool = NULL;
    engine->entry_count = 0;
    engine->entry_cap = 0;
    engine->node_count = 0;
    engine->node_cap = 0;
    engine->exact_pool_count = 0;
    engine->subtree_pool_count = 0;
}

const py9_entry_t *py9_find_best_text(const pinyin9_t *engine, const char *text) {
    const py9_entry_t *best = NULL;
    size_t i;
    for (i = 0; i < engine->entry_count; ++i) {
        const py9_entry_t *entry = &engine->entries[i];
        if (strcmp(entry->text, text) == 0 &&
            (best == NULL || entry->base_score > best->base_score)) {
            best = entry;
        }
    }
    return best;
}
