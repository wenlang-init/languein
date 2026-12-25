#include "t26.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define T26_CLI_MAX_LINE 1024u
#define T26_CLI_SCREEN_CAP 4096u

static void cli_enable_utf8(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

static const char *cli_kind_label(t26_candidate_kind_t kind) {
    switch (kind) {
    case T26_CAND_EXACT: return "精确";
    case T26_CAND_COMPLETION: return "智能补齐";
    case T26_CAND_FUZZY: return "纠错";
    case T26_CAND_PREDICTION: return "下一词预测";
    default: return "未知";
    }
}

static void cli_print_candidates(const char *input, const t26_candidates_t *out) {
    size_t i;
    if (out->count == 0u) {
        printf("  （无候选）\n");
        return;
    }
    if (input[0] == '\0') printf("  下一词推荐（#序号上屏）：\n");
    else printf("  候选（输入 %s；#序号上屏）：\n", input);
    for (i = 0; i < out->count; ++i) {
        const t26_candidate_t *c = &out->items[i];
        printf("  [%zu] %s  | 拼音: %s | 键: %s | 首字母: %s | %s", i + 1u, c->text,
               c->pinyin, c->keys, c->initials, cli_kind_label(c->kind));
        if (c->abbreviated) printf("（简拼/混拼）");
        if (c->kind == T26_CAND_FUZZY) printf("（编辑距离 %d）", c->correction_distance);
        printf("\n");
    }
}

static t26_error_t cli_show(t26_engine_t *engine, const char *input,
                            const t26_query_options_t *options, t26_candidates_t *keep) {
    t26_candidates_t out = {NULL, 0u, 0u};
    t26_error_t err = t26_query(engine, input, options, &out);
    if (err != T26_OK) {
        fprintf(stderr, "查询失败：%s (%d)\n", t26_strerror(err), (int)err);
        return err;
    }
    cli_print_candidates(input, &out);
    if (keep != NULL) { t26_candidates_free(keep); *keep = out; }
    else t26_candidates_free(&out);
    return T26_OK;
}

static void cli_usage(FILE *stream) {
    fprintf(stream,
            "t26_cli %s — T26 全键盘拼音输入引擎命令行演示\n"
            "\n用法：\n"
            "  t26_cli [--interactive] [--limit N] [选项]\n"
            "  t26_cli --query <拼音/简拼字母串> [--limit N] [选项]\n"
            "  t26_cli --demo\n"
            "\n输入示例：zhongguo（全拼）、zg（简拼）、zhongg（混拼）、zhonggu（补齐）、xi'an（边界）。\n"
            "\n模式：\n"
            "  -i, --interactive    交互模式（默认）。输入字母查询；#序号上屏；空行看预测。\n"
            "  --query <letters>    单次查询后退出；空字符串返回预测/起始推荐。\n"
            "  --demo               运行脚本化功能演示。\n"
            "\n选项：\n"
            "  --limit <n>          最多显示 n 个候选（1-64，默认 10）。\n"
            "  --no-completion      关闭智能补齐。\n"
            "  --no-abbreviation    关闭简拼/混拼，只允许完整全拼。\n"
            "  --no-fuzzy           关闭编辑距离 1 的纠错回退。\n"
            "  --force-fuzzy        即使已有结果也追加纠错候选。\n"
            "  --version / -h       显示版本 / 本帮助。\n"
            "\n交互命令： #N 上屏；r 清空上下文与屏幕（保留学习）；c 清空学习与上下文；h 帮助；q 退出。\n",
            t26_version());
}

static void cli_trim(char *s) {
    size_t len = strlen(s);
    char *start = s;
    while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n') ++start;
    if (start != s) memmove(s, start, strlen(start) + 1u);
    len = strlen(s);
    while (len > 0u && (s[len - 1u] == ' ' || s[len - 1u] == '\t' || s[len - 1u] == '\r' || s[len - 1u] == '\n')) {
        s[--len] = '\0';
    }
}

static int cli_is_letters_input(const char *s) {
    size_t i;
    int has_letter = 0;
    for (i = 0; s[i] != '\0'; ++i) {
        char c = s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) has_letter = 1;
        else if (c != ' ' && c != '\t' && c != '\'') return 0;
    }
    return has_letter;
}

static void cli_interactive_help(void) {
    printf("交互帮助：\n"
           "  输入字母串（全拼/简拼/混拼，空格或撇号表示音节边界）→ 查看候选。\n"
           "  #N → 上屏第 N 个候选并刷新下一词预测；可直接再 #N 连续上屏。\n"
           "  直接回车 → 查看当前上下文的下一词预测。\n"
           "  r → 清空上下文与屏幕，保留学习；c → 清空全部用户学习；q → 退出。\n");
}

static int cli_interactive(t26_engine_t *engine, const t26_query_options_t *options) {
    char line[T26_CLI_MAX_LINE];
    char screen[T26_CLI_SCREEN_CAP];
    t26_candidates_t last = {NULL, 0u, 0u};
    int exit_code = 0;
    screen[0] = '\0';
    printf("t26 %s 交互模式。输入拼音字母查询，#N 上屏，h 帮助，q 退出。\n", t26_version());
    cli_show(engine, "", options, &last);
    for (;;) {
        printf("\nT26> ");
        fflush(stdout);
        if (fgets(line, (int)sizeof(line), stdin) == NULL) { printf("\n"); break; }
        cli_trim(line);
        if (line[0] == '\0') { cli_show(engine, "", options, &last); continue; }
        if (strcmp(line, "q") == 0 || strcmp(line, "quit") == 0 || strcmp(line, "exit") == 0) break;
        if (strcmp(line, "h") == 0 || strcmp(line, "?") == 0 || strcmp(line, "help") == 0) { cli_interactive_help(); continue; }
        if (strcmp(line, "r") == 0) {
            t26_reset_context(engine);
            screen[0] = '\0';
            t26_candidates_free(&last);
            printf("已重置上下文与屏幕，保留用户学习。\n");
            cli_show(engine, "", options, &last);
            continue;
        }
        if (strcmp(line, "c") == 0) {
            t26_clear_user_model(engine);
            screen[0] = '\0';
            t26_candidates_free(&last);
            printf("已清空用户学习、上下文与屏幕，恢复冷启动。\n");
            cli_show(engine, "", options, &last);
            continue;
        }
        if (line[0] == '#') {
            char *endptr = NULL;
            long index;
            const t26_candidate_t *chosen;
            t26_error_t err;
            errno = 0;
            index = strtol(line + 1, &endptr, 10);
            if (errno != 0 || endptr == line + 1 || *endptr != '\0' || index < 1 || (size_t)index > last.count) {
                printf("无效的候选序号。请先查询，再输入 #1 到 #%zu。\n", last.count);
                continue;
            }
            chosen = &last.items[(size_t)index - 1u];
            if (strlen(screen) + strlen(chosen->text) >= sizeof(screen)) {
                printf("屏幕缓冲区已满，请按 r 重置上下文后继续。\n");
                continue;
            }
            err = t26_commit(engine, chosen->text);
            if (err != T26_OK) { fprintf(stderr, "上屏失败：%s\n", t26_strerror(err)); exit_code = 2; continue; }
            strcat(screen, chosen->text);
            printf("已上屏：%s\n当前文本：%s\n", chosen->text, screen);
            cli_show(engine, "", options, &last);
            continue;
        }
        if (cli_is_letters_input(line)) {
            t26_candidates_t out = {NULL, 0u, 0u};
            t26_error_t err = t26_query(engine, line, options, &out);
            if (err != T26_OK) { fprintf(stderr, "查询失败：%s\n", t26_strerror(err)); continue; }
            cli_print_candidates(line, &out);
            t26_candidates_free(&last);
            last = out;
            continue;
        }
        printf("无法识别。输入 a-z 字母串查询，#N 上屏，h 查看帮助，q 退出。\n");
    }
    t26_candidates_free(&last);
    return exit_code;
}

static int cli_demo(void) {
    t26_engine_t *engine = t26_create();
    t26_query_options_t options;
    t26_candidates_t out = {NULL, 0u, 0u};
    t26_stats_t stats;
    int exit_code = 0;
    if (engine == NULL) { fprintf(stderr, "无法创建引擎（内存不足或内置词库损坏）\n"); return 2; }
    t26_query_options_init(&options);
    options.max_candidates = 6;
    printf("== t26 %s T26 全键盘拼音引擎演示 ==\n\n", t26_version());
    t26_get_stats(engine, &stats);
    printf("[1] 词库统计：%zu 词条，生成 %zu 个全拼/简拼/混拼形态，Trie 节点 %zu\n\n",
           stats.entries, stats.forms, stats.trie_nodes);
    printf("[2] 全拼：zhongguo → 中国\n");
    cli_show(engine, "zhongguo", &options, NULL);
    printf("\n[3] 简拼：zg → 中国 / 这个 / 最高 …\n");
    cli_show(engine, "zg", &options, NULL);
    printf("\n[4] 混拼：zhongg 与 zguo 都能完整匹配中国\n");
    cli_show(engine, "zhongg", &options, NULL);
    printf("\n[5] 智能补齐：zhonggu 补出 zhongguo → 中国\n");
    cli_show(engine, "zhonggu", &options, NULL);
    printf("\n[6] 音节边界：xi'an 只按 xi + an 解析，首位是西安而不是先\n");
    cli_show(engine, "xi'an", &options, NULL);
    printf("\n[7] 纠错回退：zhonhguo（g 误打成 h）→ 中国\n");
    cli_show(engine, "zhonhguo", &options, NULL);
    printf("\n[8] 上下文预测：上屏“你好”后输入 ma，“吗”获得上下文加分\n");
    if (t26_commit(engine, "你好") != T26_OK) exit_code = 2;
    if (exit_code == 0) cli_show(engine, "ma", &options, NULL);
    printf("\n[9] 下一词预测：上屏“你好”后空输入\n");
    if (exit_code == 0) {
        t26_candidates_free(&out);
        cli_show(engine, "", &options, &out);
    }
    printf("\n演示结束。\n");
    t26_candidates_free(&out);
    t26_destroy(engine);
    return exit_code;
}

static int cli_parse_limit(const char *text, int *limit) {
    char *endptr = NULL;
    long value;
    errno = 0;
    value = strtol(text, &endptr, 10);
    if (errno != 0 || endptr == text || *endptr != '\0' || value < 1 || value > T26_MAX_CANDIDATES) return -1;
    *limit = (int)value;
    return 0;
}

int main(int argc, char **argv) {
    const char *query = NULL;
    int do_demo = 0, limit = 10, i;
    uint32_t flags = 0u;
    t26_query_options_t options;
    t26_engine_t *engine;
    int exit_code;
    cli_enable_utf8();
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) { cli_usage(stdout); return 0; }
        else if (strcmp(argv[i], "--version") == 0) { printf("t26 %s\n", t26_version()); return 0; }
        else if (strcmp(argv[i], "--demo") == 0) do_demo = 1;
        else if (strcmp(argv[i], "--interactive") == 0 || strcmp(argv[i], "-i") == 0) { /* default */ }
        else if (strcmp(argv[i], "--query") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "--query 需要一个参数\n"); return 2; }
            query = argv[++i];
        } else if (strcmp(argv[i], "--limit") == 0) {
            if (i + 1 >= argc || cli_parse_limit(argv[i + 1], &limit) != 0) { fprintf(stderr, "--limit 需要 1-64 的整数\n"); return 2; }
            ++i;
        } else if (strcmp(argv[i], "--no-completion") == 0) flags |= (uint32_t)T26_QUERY_NO_COMPLETION;
        else if (strcmp(argv[i], "--no-abbreviation") == 0) flags |= (uint32_t)T26_QUERY_NO_ABBREVIATION;
        else if (strcmp(argv[i], "--no-fuzzy") == 0) flags |= (uint32_t)T26_QUERY_NO_FUZZY;
        else if (strcmp(argv[i], "--force-fuzzy") == 0) flags |= (uint32_t)T26_QUERY_FORCE_FUZZY;
        else { fprintf(stderr, "未知参数：%s\n\n", argv[i]); cli_usage(stderr); return 2; }
    }
    if (do_demo) return cli_demo();
    t26_query_options_init(&options);
    options.max_candidates = limit;
    options.flags = flags;
    engine = t26_create();
    if (engine == NULL) { fprintf(stderr, "无法创建引擎（内存不足或内置词库损坏）\n"); return 2; }
    if (query != NULL) {
        t26_candidates_t out = {NULL, 0u, 0u};
        t26_error_t err = t26_query(engine, query, &options, &out);
        if (err != T26_OK) { fprintf(stderr, "查询失败：%s (%d)\n", t26_strerror(err), (int)err); t26_destroy(engine); return 2; }
        cli_print_candidates(query, &out);
        t26_candidates_free(&out);
        exit_code = 0;
    } else {
        exit_code = cli_interactive(engine, &options);
    }
    t26_destroy(engine);
    return exit_code;
}
