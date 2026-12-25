#include "t26.h"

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

static double bench_query(t26_engine_t *engine, const char *input, int max_queries, double min_seconds,
                          int *iterations_out, int *count_out) {
    t26_candidates_t out = {NULL, 0u, 0u};
    double start, elapsed;
    int iterations = 0;
    uint64_t sink = 0u;
    if (t26_query(engine, input, NULL, &out) != T26_OK) {
        fprintf(stderr, "warmup query failed for %s\n", input);
        exit(1);
    }
    *count_out = (int)out.count;
    sink += (uint64_t)out.count;
    if (out.count > 0u) sink += (unsigned char)out.items[0].keys[0];
    t26_candidates_free(&out);
    start = bench_now_seconds();
    do {
        if (t26_query(engine, input, NULL, &out) != T26_OK) {
            fprintf(stderr, "query failed for %s\n", input);
            exit(1);
        }
        sink += (uint64_t)out.count;
        if (out.count > 0u) sink += (unsigned char)out.items[0].keys[0];
        t26_candidates_free(&out);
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
        {"zho", "prefix zho", 1000, 0.20},
        {"zhong", "full zhong", 1000, 0.20},
        {"zhonggu", "completion zhonggu", 1000, 0.20},
        {"zhongguo", "full zhongguo", 1000, 0.20},
        {"zg", "abbrev zg", 1000, 0.20},
        {"zhongg", "mixed zhongg", 1000, 0.20},
        {"zhongguoren", "word zhongguoren", 500, 0.20},
        {"jintiantianqihenhao", "sentence 19 letters", 200, 0.20},
        {"zhonhguo", "typo zhonhguo (fuzzy)", 100, 0.20},
        {"nihap", "typo nihap (fuzzy)", 100, 0.20}
    };
    t26_engine_t *engine;
    t26_stats_t stats;
    double create_elapsed = 0.0;
    int i;
    int runs = 3;
    printf("t26 %s benchmark (stdlib memory + CPU; results vary by machine)\n", t26_version());
    for (i = 0; i < runs; ++i) {
        double start = bench_now_seconds();
        t26_engine_t *temp = t26_create();
        if (temp == NULL) { fprintf(stderr, "t26_create failed\n"); return 1; }
        create_elapsed += bench_now_seconds() - start;
        t26_destroy(temp);
    }
    printf("create+load+forms+index+destroy: %.3f ms average over %d runs\n",
           create_elapsed * 1000.0 / (double)runs, runs);
    engine = t26_create();
    if (engine == NULL) return 1;
    t26_get_stats(engine, &stats);
    printf("lexicon: %zu entries, %zu chars, %zu words, %zu forms, %zu trie nodes\n\n",
           stats.entries, stats.characters, stats.words, stats.forms, stats.trie_nodes);
    for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); ++i) {
        double elapsed;
        int iterations = 0, count = 0;
        double avg_us;
        elapsed = bench_query(engine, cases[i].input, cases[i].max_queries, cases[i].min_seconds,
                              &iterations, &count);
        avg_us = elapsed * 1e6 / (double)iterations;
        printf("%-32s %9.1f us/query  (%5d queries, %.3f s, %d candidates)\n",
               cases[i].label, avg_us, iterations, elapsed, count);
    }
    t26_destroy(engine);
    printf("\nchecksum: %llu\n", (unsigned long long)g_sink);
    return 0;
}
