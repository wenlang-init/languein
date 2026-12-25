#include "pinyin9.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define CLI_MAX_LINE 1024u
#define CLI_SCREEN_CAP 4096u

static void cli_enable_utf8_console(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

static const char *cli_kind_label(pinyin9_candidate_kind_t kind) {
    switch (kind) {
    case PY9_CAND_EXACT: return "精确";
    case PY9_CAND_COMPLETION: return "智能补齐";
    case PY9_CAND_FUZZY: return "纠错";
    case PY9_CAND_PREDICTION: return "下一词预测";
    default: return "未知";
    }
}

static void cli_print_candidates(const char *input, const pinyin9_candidates_t *out) {
    size_t i;
    if (out->count == 0u) {
        if (input[0] == '\0') {
            printf("  （暂无推荐）\n");
        } else {
            printf("  （无候选，可试试减少输入或检查数字 2-9）\n");
        }
        return;
    }
    if (input[0] == '\0') {
        printf("  下一词推荐（#序号可上屏，再按一次可连续选择）：\n");
    } else {
        printf("  候选（输入 %s；#序号上屏）：\n", input);
    }
    for (i = 0; i < out->count; ++i) {
        const pinyin9_candidate_t *c = &out->items[i];
        printf("  [%zu] %s  | 拼音: %s | 数字: %s | %s", i + 1u, c->text,
               c->pinyin, c->digits, cli_kind_label(c->kind));
        if (c->kind == PY9_CAND_FUZZY) {
            printf("（编辑距离 %d）", c->correction_distance);
        }
        printf("\n");
    }
}

static pinyin9_error_t cli_show(pinyin9_t *engine, const char *input,
                                const pinyin9_query_options_t *options,
                                pinyin9_candidates_t *keep) {
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    pinyin9_error_t err = pinyin9_query(engine, input, options, &out);
    if (err != PY9_OK) {
        fprintf(stderr, "查询失败：%s (%d)\n", pinyin9_strerror(err), (int)err);
        return err;
    }
    cli_print_candidates(input, &out);
    if (keep != NULL) {
        pinyin9_candidates_free(keep);
        *keep = out;
    } else {
        pinyin9_candidates_free(&out);
    }
    return PY9_OK;
}

static void cli_usage(FILE *stream) {
    fprintf(stream,
            "pinyin9_cli %s — 九宫格拼音输入引擎命令行演示\n"
            "\n"
            "用法：\n"
            "  pinyin9_cli [--interactive] [--limit N] [选项]\n"
            "  pinyin9_cli --query <2-9数字串> [--limit N] [选项]\n"
            "  pinyin9_cli --demo\n"
            "\n"
            "模式：\n"
            "  -i, --interactive    交互模式（默认）。输入数字查询；#序号上屏；\n"
            "                      直接回车查看下一词预测。\n"
            "  --query <digits>     单次查询后退出；空字符串返回下一词/起始推荐。\n"
            "  --demo               运行脚本化功能演示。\n"
            "\n"
            "选项：\n"
            "  --limit <n>          最多显示 n 个候选（1-64，默认 10）。\n"
            "  --no-completion      关闭智能补齐。\n"
            "  --no-fuzzy           关闭编辑距离 1 的纠错。\n"
            "  --force-fuzzy        即使已有结果也追加纠错候选。\n"
            "  --version            显示版本。\n"
            "  -h, --help           显示本帮助。\n"
            "\n"
            "交互命令：\n"
            "  #N     上屏第 N 个候选并显示下一词推荐；随后可直接按 #N 继续选词。\n"
            "  r      清空当前上下文与已上屏文本，保留用户学习。\n"
            "  c      清空用户学习与上下文，恢复冷启动。\n"
            "  h      显示交互帮助。\n"
            "  q      退出。\n"
            "\n"
            "示例：pinyin9_cli --query 9466 --limit 8\n",
            pinyin9_version());
}

static void cli_trim(char *s) {
    size_t len = strlen(s);
    char *start = s;
    while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n') {
        ++start;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1u);
    }
    len = strlen(s);
    while (len > 0u && (s[len - 1u] == ' ' || s[len - 1u] == '\t' ||
                        s[len - 1u] == '\r' || s[len - 1u] == '\n')) {
        s[--len] = '\0';
    }
}

static int cli_is_digits_input(const char *s) {
    size_t i;
    int has_digit = 0;
    for (i = 0; s[i] != '\0'; ++i) {
        char c = s[i];
        if (c >= '2' && c <= '9') {
            has_digit = 1;
        } else if (c != ' ' && c != '\t' && c != '\'') {
            return 0;
        }
    }
    return has_digit;
}

static void cli_interactive_help(void) {
    printf("交互帮助：\n"
           "  输入 2-9 的数字串（空格或撇号可分段）后回车 → 查看精确/补齐/纠错候选。\n"
           "  #N → 上屏第 N 个候选；上屏后自动显示下一词预测，可继续 #N 连续选词。\n"
           "  直接回车 → 查看当前上下文的下一词预测。\n"
           "  r → 清空当前上下文与屏幕，保留用户学习；c → 清空全部用户学习。\n"
           "  q → 退出。\n");
}

static int cli_interactive(pinyin9_t *engine, const pinyin9_query_options_t *options) {
    char line[CLI_MAX_LINE];
    char screen[CLI_SCREEN_CAP];
    pinyin9_candidates_t last = {NULL, 0u, 0u};
    int exit_code = 0;
    screen[0] = '\0';
    printf("pinyin9 %s 交互模式。输入数字查询，#N 上屏，h 帮助，q 退出。\n", pinyin9_version());
    cli_show(engine, "", options, &last);
    for (;;) {
        printf("\n九宫格> ");
        fflush(stdout);
        if (fgets(line, (int)sizeof(line), stdin) == NULL) {
            printf("\n");
            break;
        }
        cli_trim(line);
        if (line[0] == '\0') {
            cli_show(engine, "", options, &last);
            continue;
        }
        if (strcmp(line, "q") == 0 || strcmp(line, "quit") == 0 || strcmp(line, "exit") == 0) {
            break;
        }
        if (strcmp(line, "h") == 0 || strcmp(line, "?") == 0 || strcmp(line, "help") == 0) {
            cli_interactive_help();
            continue;
        }
        if (strcmp(line, "r") == 0) {
            pinyin9_reset_context(engine);
            screen[0] = '\0';
            pinyin9_candidates_free(&last);
            printf("已重置上下文与屏幕，保留用户学习。\n");
            cli_show(engine, "", options, &last);
            continue;
        }
        if (strcmp(line, "c") == 0) {
            pinyin9_clear_user_model(engine);
            screen[0] = '\0';
            pinyin9_candidates_free(&last);
            printf("已清空用户学习、上下文与屏幕，恢复冷启动。\n");
            cli_show(engine, "", options, &last);
            continue;
        }
        if (line[0] == '#') {
            char *endptr = NULL;
            long index;
            const pinyin9_candidate_t *chosen;
            pinyin9_error_t err;
            errno = 0;
            index = strtol(line + 1, &endptr, 10);
            if (errno != 0 || endptr == line + 1 || *endptr != '\0' || index < 1 ||
                (size_t)index > last.count) {
                printf("无效的候选序号。请先查询，再输入 #1 到 #%zu。\n", last.count);
                continue;
            }
            chosen = &last.items[(size_t)index - 1u];
            if (strlen(screen) + strlen(chosen->text) >= sizeof(screen)) {
                printf("屏幕缓冲区已满，请按 r 重置上下文后继续。\n");
                continue;
            }
            err = pinyin9_commit(engine, chosen->text);
            if (err != PY9_OK) {
                fprintf(stderr, "上屏失败：%s\n", pinyin9_strerror(err));
                exit_code = 2;
                continue;
            }
            strcat(screen, chosen->text);
            printf("已上屏：%s\n当前文本：%s\n", chosen->text, screen);
            cli_show(engine, "", options, &last);
            continue;
        }
        if (cli_is_digits_input(line)) {
            pinyin9_candidates_t out = {NULL, 0u, 0u};
            pinyin9_error_t err = pinyin9_query(engine, line, options, &out);
            if (err != PY9_OK) {
                fprintf(stderr, "查询失败：%s\n", pinyin9_strerror(err));
                continue;
            }
            cli_print_candidates(line, &out);
            pinyin9_candidates_free(&last);
            last = out;
            continue;
        }
        printf("无法识别。输入 2-9 数字查询，#N 上屏，h 查看帮助，q 退出。\n");
    }
    pinyin9_candidates_free(&last);
    return exit_code;
}

static int cli_demo(void) {
    pinyin9_t *engine = pinyin9_create();
    pinyin9_query_options_t options;
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    pinyin9_stats_t stats;
    int exit_code = 0;
    if (engine == NULL) {
        fprintf(stderr, "无法创建引擎（内存不足或内置词库损坏）\n");
        return 2;
    }
    pinyin9_query_options_init(&options);
    options.max_candidates = 8;
    printf("== pinyin9 %s 功能演示 ==\n\n", pinyin9_version());
    pinyin9_get_stats(engine, &stats);
    printf("[1] 词库统计：%zu 词条（单字 %zu、多字词 %zu），Trie 节点 %zu\n\n",
           stats.entries, stats.characters, stats.words, stats.trie_nodes);
    printf("[2] 智能补齐：只输入 9466（zhong 的前 4 位），补出“中/中国”等：\n");
    cli_show(engine, "9466", &options, NULL);
    printf("\n[3] 同音与边界：输入 9426，既可能是“先”(xian)，也可能是“西安”(xi'an)：\n");
    cli_show(engine, "9426", &options, NULL);
    printf("\n[4] 组句：输入 962464（wo ai ni），词库没有整句也能逐词拼接：\n");
    cli_show(engine, "962464", &options, NULL);
    printf("\n[5] 纠错回退：把 ni hao 的最后一键从 6 误打成 7（64427）：\n");
    cli_show(engine, "64427", &options, NULL);
    printf("\n[6] 上下文预测：上屏“你好”后，下一词推荐“吗/世界/朋友”等：\n");
    if (pinyin9_commit(engine, "你好") != PY9_OK) {
        exit_code = 2;
    }
    cli_show(engine, "", &options, &out);
    printf("\n[7] 连续学习：上屏“你好”后，再上屏“朋友”两次：\n");
    if (exit_code == 0 && pinyin9_commit(engine, "朋友") != PY9_OK) exit_code = 2;
    if (exit_code == 0 && pinyin9_commit(engine, "你好") != PY9_OK) exit_code = 2;
    if (exit_code == 0 && pinyin9_commit(engine, "朋友") != PY9_OK) exit_code = 2;
    if (exit_code == 0) {
        pinyin9_candidates_free(&out);
        cli_show(engine, "", &options, &out);
    }
    printf("\n演示结束。\n");
    pinyin9_candidates_free(&out);
    pinyin9_destroy(engine);
    return exit_code;
}

static int cli_parse_limit(const char *text, int *limit) {
    char *endptr = NULL;
    long value;
    errno = 0;
    value = strtol(text, &endptr, 10);
    if (errno != 0 || endptr == text || *endptr != '\0' || value < 1 || value > PY9_MAX_CANDIDATES) {
        return -1;
    }
    *limit = (int)value;
    return 0;
}

int main(int argc, char **argv) {
    const char *query = NULL;
    int do_demo = 0;
    int limit = 10;
    uint32_t flags = 0u;
    int i;
    pinyin9_query_options_t options;
    pinyin9_t *engine;
    int exit_code;

    cli_enable_utf8_console();
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            cli_usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("pinyin9 %s\n", pinyin9_version());
            return 0;
        } else if (strcmp(argv[i], "--demo") == 0) {
            do_demo = 1;
        } else if (strcmp(argv[i], "--interactive") == 0 || strcmp(argv[i], "-i") == 0) {
            /* 默认模式，保留该开关便于脚本显式调用。 */
        } else if (strcmp(argv[i], "--query") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "--query 需要一个参数\n");
                return 2;
            }
            query = argv[++i];
        } else if (strcmp(argv[i], "--limit") == 0) {
            if (i + 1 >= argc || cli_parse_limit(argv[i + 1], &limit) != 0) {
                fprintf(stderr, "--limit 需要 1-64 的整数\n");
                return 2;
            }
            ++i;
        } else if (strcmp(argv[i], "--no-completion") == 0) {
            flags |= (uint32_t)PY9_QUERY_NO_COMPLETION;
        } else if (strcmp(argv[i], "--no-fuzzy") == 0) {
            flags |= (uint32_t)PY9_QUERY_NO_FUZZY;
        } else if (strcmp(argv[i], "--force-fuzzy") == 0) {
            flags |= (uint32_t)PY9_QUERY_FORCE_FUZZY;
        } else {
            fprintf(stderr, "未知参数：%s\n\n", argv[i]);
            cli_usage(stderr);
            return 2;
        }
    }

    if (do_demo) {
        return cli_demo();
    }
    pinyin9_query_options_init(&options);
    options.max_candidates = limit;
    options.flags = flags;
    engine = pinyin9_create();
    if (engine == NULL) {
        fprintf(stderr, "无法创建引擎（内存不足或内置词库损坏）\n");
        return 2;
    }
    if (query != NULL) {
        pinyin9_candidates_t out = {NULL, 0u, 0u};
        pinyin9_error_t err = pinyin9_query(engine, query, &options, &out);
        if (err != PY9_OK) {
            fprintf(stderr, "查询失败：%s (%d)\n", pinyin9_strerror(err), (int)err);
            pinyin9_destroy(engine);
            return 2;
        }
        cli_print_candidates(query, &out);
        pinyin9_candidates_free(&out);
        exit_code = 0;
    } else {
        exit_code = cli_interactive(engine, &options);
    }
    pinyin9_destroy(engine);
    return exit_code;
}
