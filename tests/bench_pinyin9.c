#include "pinyin9.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static volatile uint64_t g_sink = 0u;

static double bench_now_seconds(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static double bench_query(pinyin9_t *engine, const char *input, int max_queries, double min_seconds,
                          int *iterations_out, int *count_out) {
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    double start;
    double elapsed;
    int iterations = 0;
    uint64_t sink = 0u;
    if (pinyin9_query(engine, input, NULL, &out) != PY9_OK) {
        fprintf(stderr, "warmup query failed for %s\n", input);
        exit(1);
    }
    *count_out = (int)out.count;
    sink += (uint64_t)out.count;
    if (out.count > 0u) sink += (unsigned char)out.items[0].digits[0];
    pinyin9_candidates_free(&out);
    start = bench_now_seconds();
    do {
        if (pinyin9_query(engine, input, NULL, &out) != PY9_OK) {
            fprintf(stderr, "query failed for %s\n", input);
            exit(1);
        }
        sink += (uint64_t)out.count;
        if (out.count > 0u) sink += (unsigned char)out.items[0].digits[0];
        pinyin9_candidates_free(&out);
        ++iterations;
        elapsed = bench_now_seconds() - start;
    } while (iterations < max_queries && elapsed < min_seconds);
    g_sink += sink;
    *iterations_out = iterations;
    return elapsed;
}

int main(void) {
    static const struct {
        const char *input;
        const char *label;
        int max_queries;
        double min_seconds;
    } cases[] = {
        {"94", "prefix 94", 2000, 0.25},
        {"94264", "exact xiang", 2000, 0.25},
        {"9466", "completion 9466", 2000, 0.25},
        {"94664486", "word zhongguo", 2000, 0.25},
        {"5468426842674436426", "sentence 19 digits", 1000, 0.25},
        {"64427", "typo 64427 (fuzzy)", 200, 0.20},
        {"644267", "extra digit 644267 (fuzzy)", 200, 0.20},
        {"5468426842674436427", "long typo 19 digits (fuzzy)", 20, 0.15}
    };
    pinyin9_t *engine;
    pinyin9_stats_t stats;
    double create_start;
    double create_elapsed = 0.0;
    int i;
    int runs = 5;
    printf("pinyin9 %s benchmark (stdlib memory + CPU; results vary by machine)\n", pinyin9_version());
    for (i = 0; i < runs; ++i) {
        double start = bench_now_seconds();
        pinyin9_t *temp = pinyin9_create();
        if (temp == NULL) {
            fprintf(stderr, "pinyin9_create failed\n");
            return 1;
        }
        create_elapsed += bench_now_seconds() - start;
        pinyin9_destroy(temp);
    }
    create_start = create_elapsed;
    printf("create+load+index+destroy: %.3f ms average over %d runs\n",
           create_start * 1000.0 / (double)runs, runs);
    engine = pinyin9_create();
    if (engine == NULL) return 1;
    pinyin9_get_stats(engine, &stats);
    printf("lexicon: %zu entries, %zu chars, %zu words, %zu trie nodes\n\n",
           stats.entries, stats.characters, stats.words, stats.trie_nodes);
    for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); ++i) {
        double elapsed;
        int iterations = 0;
        int count = 0;
        double avg_us;
        elapsed = bench_query(engine, cases[i].input, cases[i].max_queries, cases[i].min_seconds,
                              &iterations, &count);
        avg_us = elapsed * 1e6 / (double)iterations;
        printf("%-34s %8.1f us/query  (%5d queries, %.3f s, %d candidates)\n",
               cases[i].label, avg_us, iterations, elapsed, count);
    }
    pinyin9_destroy(engine);
    printf("\nchecksum: %llu\n", (unsigned long long)g_sink);
    return 0;
}
