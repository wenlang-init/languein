#include "hwr.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define CLI_MAX_FILE (4 * 1024 * 1024)
#define CLI_DEMO_CHARS "中国你好我手"

static void cli_enable_utf8(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

static void cli_usage(FILE *stream) {
    fprintf(stream,
            "hwr_cli %s — 离线手写单字识别引擎命令行演示\n"
            "识别后端：PP-OCRv6 small（Apache-2.0）+ ONNX Runtime（MIT），完全本地推理。\n"
            "\n用法：\n"
            "  hwr_cli --template <汉字>            输出该字的模板笔迹（图像坐标 x 向右、y 向下）\n"
            "  hwr_cli --query \"<笔迹数据>\"         识别内联笔迹\n"
            "  hwr_cli --file <path>                识别文件中的笔迹\n"
            "  hwr_cli --demo                       运行内置演示（模板识别、抖动、部分笔画、exact-only）\n"
            "\n笔迹格式：点写作 x,y（任意单位，x 向右、y 向下），同一笔的点用空格分隔，笔画用分号 ';' 或换行分隔。\n"
            "示例：hwr_cli --query \"10,20 50,22 90,25; 20,60 60,55 100,60\"\n"
            "文件中可用 # 开头注释。识别不要求笔顺，笔画数也不必与标准笔画数一致。\n"
            "\n选项：\n"
            "  --limit <n>          最多显示 n 个候选（1-32，默认 10）。\n"
            "  --exact-only         只返回模板笔画数与输入笔画数相同的候选（仅模板库 3500 字）。\n"
            "  --version / -h       显示版本 / 本帮助。\n"
            "\n运行时文件：onnxruntime.dll 与 models\\ppocrv6\\{ppocrv6_small_rec.onnx,dict_v6.txt}，\n"
            "默认在程序目录及当前目录查找，也可用 HWR_PPOCR_MODEL / HWR_PPOCR_DICT / HWR_ORT_DLL 指定。\n"
            "模型来自 PaddleOCR（Apache-2.0）；ONNX Runtime（MIT）；示例模板来自 hanzi-writer-data（Arphic PL，全文见 LICENSES/ARPHICPL.TXT）。\n"
            "许可与声明见 LICENSES/ 与 THIRD_PARTY_NOTICES.md。\n",
            hwr_version());
}

static int cli_parse_limit(const char *text, int *limit) {
    char *endptr = NULL;
    long value;
    errno = 0;
    value = strtol(text, &endptr, 10);
    if (errno != 0 || endptr == text || *endptr != '\0' || value < 1 || value > HWR_MAX_CANDIDATES) return -1;
    *limit = (int)value;
    return 0;
}

static void cli_print_candidates(const hwr_candidates_t *out, size_t input_strokes) {
    size_t i;
    if (out->count == 0u) {
        printf("  无候选（输入 %zu 笔）\n", input_strokes);
        return;
    }
    printf("  候选（输入 %zu 笔，显示 %zu 个；按模型置信度降序）：\n", input_strokes, out->count);
    for (i = 0; i < out->count; ++i) {
        const hwr_candidate_t *c = &out->items[i];
        const char *tag = c->complete ? "complete"
                           : (c->stroke_count > 0u ? "stroke count differs" : "no template");
        printf("  [%zu] %s | confidence=%.1f%% | distance=%.4f | 笔画 %u/%u | %s\n",
               i + 1u, c->text, c->score * 100.0, c->distance, c->matched_strokes, c->stroke_count, tag);
    }
}

static int cli_parse_strokes(const char *text, hwr_point_t *storage, hwr_stroke_t *strokes,
                             size_t *out_count, char *errbuf, size_t errcap) {
    size_t stroke_count = 0u, point_count = 0u, i = 0u;
    const char *p = text;
    while (*p != '\0') {
        char token[160];
        size_t len = 0u;
        char *endptr = NULL;
        double x, y;
        while (*p != '\0' && isspace((unsigned char)*p)) {
            if (*p == '\n') {
                if (point_count > 0u) {
                    strokes[stroke_count].points = storage + stroke_count * HWR_MAX_STROKE_POINTS;
                    strokes[stroke_count].point_count = point_count;
                    ++stroke_count; point_count = 0u;
                }
            }
            ++p;
        }
        if (*p == '\0') break;
        if (*p == '#') {
            while (*p != '\0' && *p != '\n') ++p;
            continue;
        }
        if (*p == ';') {
            if (point_count > 0u) {
                if (stroke_count >= HWR_MAX_STROKES) { snprintf(errbuf, errcap, "too many strokes (max 24)"); return -1; }
                strokes[stroke_count].points = storage + stroke_count * HWR_MAX_STROKE_POINTS;
                strokes[stroke_count].point_count = point_count;
                ++stroke_count; point_count = 0u;
            }
            ++p; continue;
        }
        while (*p != '\0' && !isspace((unsigned char)*p) && *p != ';' && *p != '#') {
            if (len + 1u < sizeof(token)) token[len++] = *p;
            ++p;
        }
        token[len] = '\0';
        if (len == 0u) continue;
        errno = 0;
        x = strtod(token, &endptr);
        if (endptr == token || *endptr != ',' || errno == ERANGE || !isfinite(x)) {
            snprintf(errbuf, errcap, "invalid point \"%s\" (expected x,y)", token); return -1;
        }
        errno = 0;
        y = strtod(endptr + 1, &endptr);
        if (*endptr != '\0' || errno == ERANGE || !isfinite(y)) {
            snprintf(errbuf, errcap, "invalid point \"%s\" (expected x,y)", token); return -1;
        }
        if (stroke_count >= HWR_MAX_STROKES) { snprintf(errbuf, errcap, "too many strokes (max 24)"); return -1; }
        if (point_count >= HWR_MAX_STROKE_POINTS) { snprintf(errbuf, errcap, "too many points in one stroke (max 512)"); return -1; }
        storage[stroke_count * HWR_MAX_STROKE_POINTS + point_count].x = (float)x;
        storage[stroke_count * HWR_MAX_STROKE_POINTS + point_count].y = (float)y;
        ++point_count;
        (void)i;
    }
    if (point_count > 0u) {
        if (stroke_count >= HWR_MAX_STROKES) { snprintf(errbuf, errcap, "too many strokes (max 24)"); return -1; }
        strokes[stroke_count].points = storage + stroke_count * HWR_MAX_STROKE_POINTS;
        strokes[stroke_count].point_count = point_count;
        ++stroke_count;
    }
    if (stroke_count == 0u) { snprintf(errbuf, errcap, "no strokes found in input"); return -1; }
    *out_count = stroke_count;
    return 0;
}

static char *cli_read_file(const char *path, size_t *size_out) {
    FILE *fp = fopen(path, "rb");
    long size;
    char *buf;
    if (fp == NULL) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    size = ftell(fp);
    if (size < 0 || size > CLI_MAX_FILE) { fclose(fp); return NULL; }
    if (fseek(fp, 0, SEEK_SET) != 0) { fclose(fp); return NULL; }
    buf = (char *)malloc((size_t)size + 1u);
    if (buf == NULL) { fclose(fp); return NULL; }
    if (fread(buf, 1u, (size_t)size, fp) != (size_t)size) { free(buf); fclose(fp); return NULL; }
    buf[size] = '\0';
    fclose(fp);
    if (size_out != NULL) *size_out = (size_t)size;
    return buf;
}

static double cli_now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static unsigned long long cli_rng_state = 0x123456789ABCDEFULL;
static double cli_urand(double lo, double hi) {
    cli_rng_state ^= cli_rng_state << 13;
    cli_rng_state ^= cli_rng_state >> 7;
    cli_rng_state ^= cli_rng_state << 17;
    return lo + (hi - lo) * ((double)(cli_rng_state >> 11) * (1.0 / 9007199254740992.0));
}

static int cli_demo(void) {
    hwr_engine_t *engine = hwr_create();
    hwr_stats_t stats;
    hwr_candidates_t out = {NULL, 0u, 0u};
    hwr_point_t template_points[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_point_t jitter_points[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    int exit_code = 0;
    size_t ci;
    if (engine == NULL) { fprintf(stderr, "无法创建引擎：请检查 onnxruntime.dll 与 models\\ppocrv6 运行时文件\n"); return 2; }
    hwr_get_stats(engine, &stats);
    printf("== hwr %s 离线手写单字识别演示 ==\n\n", hwr_version());
    printf("[1] 识别后端：PP-OCRv6 small（ONNX Runtime 本地推理）；示例模板库 %zu 个汉字、%zu 笔\n\n",
           stats.templates, stats.total_strokes);
    printf("[2] 把内置模板笔迹作为输入（模板已转为图像坐标 y 向下）：\n");
    for (ci = 0; CLI_DEMO_CHARS[ci] != '\0'; ) {
        char ch[8]; size_t n = 0u, sc = 0u, s; double t0, t1;
        unsigned char b = (unsigned char)CLI_DEMO_CHARS[ci];
        n = b < 0x80u ? 1u : (b < 0xE0u ? 2u : (b < 0xF0u ? 3u : 4u));
        memcpy(ch, CLI_DEMO_CHARS + ci, n); ch[n] = '\0'; ci += n;
        if (hwr_template_strokes(engine, ch, template_points, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) continue;
        for (s = 0; s < sc; ++s) { strokes[s].points = template_points + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS; }
        t0 = cli_now_ms();
        if (hwr_recognize(engine, strokes, sc, NULL, &out) == HWR_OK) {
            t1 = cli_now_ms();
            printf("  %s（%zu 笔）→ 首选 %s，置信度 %.1f%%，耗时 %.2f ms\n", ch, sc,
                   out.count > 0 ? out.items[0].text : "(无)",
                   out.count > 0 ? out.items[0].score * 100.0 : 0.0, t1 - t0);
            hwr_candidates_free(&out);
        }
    }
    printf("\n[3] 带随机抖动与仿射变换的手写模拟（随机位移/旋转/缩放后识别“你”）：\n");
    {
        size_t sc = 0u, s, j; double angle = cli_urand(-0.08, 0.08), scale = cli_urand(0.85, 1.15);
        double ca = cos(angle), sa = sin(angle), dx = cli_urand(-40, 40), dy = cli_urand(-40, 40);
        hwr_template_strokes(engine, "你", template_points, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc);
        for (s = 0; s < sc; ++s) {
            for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) {
                double x = template_points[s * HWR_RESAMPLE_POINTS + j].x * 300.0 + 150.0 + cli_urand(-6, 6);
                double y = template_points[s * HWR_RESAMPLE_POINTS + j].y * 300.0 + 150.0 + cli_urand(-6, 6);
                double rx = (x - 300.0) * ca - (y - 300.0) * sa, ry = (x - 300.0) * sa + (y - 300.0) * ca;
                jitter_points[s * HWR_RESAMPLE_POINTS + j].x = (float)(rx * scale + 300.0 + dx);
                jitter_points[s * HWR_RESAMPLE_POINTS + j].y = (float)(ry * scale + 300.0 + dy);
            }
            strokes[s].points = jitter_points + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS;
        }
        if (hwr_recognize(engine, strokes, sc, NULL, &out) == HWR_OK) { cli_print_candidates(&out, sc); hwr_candidates_free(&out); }
    }
    printf("\n[4] 边写边识别（只写“中”的前 2 笔，模型按当前笔迹给出猜测）：\n");
    {
        size_t sc = 0u, s;
        hwr_template_strokes(engine, "中", template_points, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc);
        for (s = 0; s < sc; ++s) { strokes[s].points = template_points + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS; }
        if (hwr_recognize(engine, strokes, 2, NULL, &out) == HWR_OK) { cli_print_candidates(&out, 2); hwr_candidates_free(&out); }
    }
    printf("\n[5] 只保留模板笔画数与输入相同的候选（--exact-only）：\n");
    {
        hwr_options_t options; size_t sc = 0u, s;
        hwr_options_init(&options); options.max_candidates = 5; options.flags = HWR_QUERY_EXACT_STROKES_ONLY;
        hwr_template_strokes(engine, "中", template_points, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc);
        for (s = 0; s < sc; ++s) { strokes[s].points = template_points + s * HWR_RESAMPLE_POINTS; strokes[s].point_count = HWR_RESAMPLE_POINTS; }
        if (hwr_recognize(engine, strokes, 2, &options, &out) == HWR_OK) { cli_print_candidates(&out, 2); hwr_candidates_free(&out); }
    }
    printf("\n演示结束。\n");
    hwr_destroy(engine);
    return exit_code;
}

int main(int argc, char **argv) {
    const char *query = NULL, *file = NULL, *template_char = NULL;
    int do_demo = 0, limit = HWR_DEFAULT_MAX_CANDIDATES, exact_only = 0, i;
    hwr_options_t options;
    hwr_engine_t *engine;
    hwr_candidates_t out = {NULL, 0u, 0u};
    hwr_point_t *storage = NULL;
    hwr_stroke_t *strokes = NULL;
    size_t stroke_count = 0u;
    int exit_code = 0;
    cli_enable_utf8();
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) { cli_usage(stdout); return 0; }
        else if (strcmp(argv[i], "--version") == 0) { printf("hwr %s\n", hwr_version()); return 0; }
        else if (strcmp(argv[i], "--demo") == 0) do_demo = 1;
        else if (strcmp(argv[i], "--exact-only") == 0) exact_only = 1;
        else if (strcmp(argv[i], "--template") == 0) { if (i + 1 >= argc) { fprintf(stderr, "--template 需要一个汉字\n"); return 2; } template_char = argv[++i]; }
        else if (strcmp(argv[i], "--query") == 0) { if (i + 1 >= argc) { fprintf(stderr, "--query 需要一个参数\n"); return 2; } query = argv[++i]; }
        else if (strcmp(argv[i], "--file") == 0) { if (i + 1 >= argc) { fprintf(stderr, "--file 需要一个路径\n"); return 2; } file = argv[++i]; }
        else if (strcmp(argv[i], "--limit") == 0) { if (i + 1 >= argc || cli_parse_limit(argv[i + 1], &limit) != 0) { fprintf(stderr, "--limit 需要 1-32 的整数\n"); return 2; } ++i; }
        else { fprintf(stderr, "未知参数：%s\n\n", argv[i]); cli_usage(stderr); return 2; }
    }
    if (do_demo) return cli_demo();
    if (template_char == NULL && query == NULL && file == NULL) { cli_usage(stdout); return 0; }
    {
        hwr_error_t create_error = hwr_create_ex(NULL, &engine);
        if (create_error != HWR_OK || engine == NULL) {
            fprintf(stderr, "无法创建引擎：%s (%d)\n", hwr_strerror(create_error), (int)create_error);
            return 2;
        }
    }
    if (template_char != NULL) {
        hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
        size_t sc = 0u, s, j;
        hwr_error_t err = hwr_template_strokes(engine, template_char, pts, HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc);
        if (err != HWR_OK) { fprintf(stderr, "模板查询失败：%s (%d)\n", hwr_strerror(err), (int)err); hwr_destroy(engine); return 2; }
        printf("# template for %s: %zu strokes, %d points per stroke, coordinates 0..1\n", template_char, sc, HWR_RESAMPLE_POINTS);
        for (s = 0; s < sc; ++s) {
            for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) printf("%s%.4f,%.4f", j == 0u ? "" : " ", pts[s * HWR_RESAMPLE_POINTS + j].x, pts[s * HWR_RESAMPLE_POINTS + j].y);
            printf("\n");
        }
        hwr_destroy(engine); return 0;
    }
    {
        char *owned = NULL;
        char errbuf[256];
        const char *text = query;
        if (file != NULL) {
            owned = cli_read_file(file, NULL);
            if (owned == NULL) { fprintf(stderr, "无法读取文件：%s\n", file); hwr_destroy(engine); return 2; }
            text = owned;
        }
        storage = (hwr_point_t *)malloc((size_t)HWR_MAX_STROKES * HWR_MAX_STROKE_POINTS * sizeof(hwr_point_t));
        strokes = (hwr_stroke_t *)calloc(HWR_MAX_STROKES, sizeof(hwr_stroke_t));
        if (storage == NULL || strokes == NULL) { fprintf(stderr, "内存不足\n"); free(owned); free(storage); free(strokes); hwr_destroy(engine); return 2; }
        errbuf[0] = '\0';
        if (cli_parse_strokes(text, storage, strokes, &stroke_count, errbuf, sizeof(errbuf)) != 0) {
            fprintf(stderr, "笔迹解析失败：%s\n", errbuf); free(owned); free(storage); free(strokes); hwr_destroy(engine); return 2;
        }
        free(owned);
    }
    hwr_options_init(&options);
    options.max_candidates = limit;
    options.flags = exact_only ? (uint32_t)HWR_QUERY_EXACT_STROKES_ONLY : 0u;
    {
        hwr_error_t err = hwr_recognize(engine, strokes, stroke_count, &options, &out);
        if (err != HWR_OK) { fprintf(stderr, "识别失败：%s (%d)\n", hwr_strerror(err), (int)err); exit_code = 2; }
        else cli_print_candidates(&out, stroke_count);
    }
    hwr_candidates_free(&out);
    free(storage); free(strokes); hwr_destroy(engine);
    return exit_code;
}
