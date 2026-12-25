# hwr 接口文档 — 公开 C API（2.0.0）

头文件：`include/hwr.h`　静态库：`build/ucrt64/libhwr.a`（CMake 别名 `hwr::hwr`）　语言：C11（可被 C++ 调用）

## 1. 快速接入

```c
#include "hwr.h"
#include <stdio.h>

int main(void) {
    hwr_engine_t *engine = NULL;
    hwr_error_t err = hwr_create_ex(NULL, &engine);   /* 自动查找 DLL / 模型 / 字典 */
    if (err != HWR_OK) {
        fprintf(stderr, "hwr_create_ex: %s (%d)\n", hwr_strerror(err), (int)err);
        return 1;
    }

    /* 任意坐标单位：x 向右、y 向下；这里示例两笔，实际可 1..24 笔 */
    static const hwr_point_t s1[] = { {100.0f, 50.0f}, {300.0f, 52.0f}, {600.0f, 48.0f}, {900.0f, 60.0f} };
    static const hwr_point_t s2[] = { {500.0f, 20.0f}, {505.0f, 300.0f}, {500.0f, 700.0f} };
    hwr_stroke_t strokes[2] = { { s1, sizeof(s1) / sizeof(s1[0]) }, { s2, sizeof(s2) / sizeof(s2[0]) } };

    hwr_candidates_t out = {0};
    err = hwr_recognize(engine, strokes, 2, NULL, &out);
    if (err == HWR_OK) {
        for (size_t i = 0; i < out.count; ++i) {
            printf("%s  %.1f%%  (template strokes: %u, complete=%d)\n",
                   out.items[i].text, out.items[i].score * 100.0,
                   out.items[i].stroke_count, out.items[i].complete);
        }
        hwr_candidates_free(&out);
    }
    hwr_destroy(engine);
    return 0;
}
```

构建链接：`gcc -std=c11 -Iinclude app.c build/ucrt64/libhwr.a -lm`（GCC；MSVC 可链接生成的导入库/静态库）。运行时把 `onnxruntime.dll`、`models/ppocrv6/ppocrv6_small_rec.onnx`、`models/ppocrv6/dict_v6.txt` 放到 exe 同目录约定位置（见第 6 节）。

## 2. 版本与常量

| 宏 | 值 | 说明 |
|---|---|---|
| `HWR_VERSION_STRING` | `"2.0.0"` | 版本字符串 |
| `HWR_VERSION_MAJOR/MINOR/PATCH` | 2 / 0 / 0 | 版本分量 |
| `HWR_RESAMPLE_POINTS` | 16 | 模板查询 API 的每笔点数 |
| `HWR_MAX_STROKES` | 24 | 单次识别最多笔画数 |
| `HWR_MAX_STROKE_POINTS` | 512 | 单笔最多点数 |
| `HWR_MAX_CANDIDATES` | 32 | 返回候选上限 |
| `HWR_DEFAULT_MAX_CANDIDATES` | 10 | 默认候选数 |
| `HWR_TEXT_CAP` | 8 | `text` 字节容量（UTF-8 单字 + NUL） |

## 3. 错误码（`hwr_error_t`）

| 值 | 名称 | 含义 |
|---:|---|---|
| 0 | `HWR_OK` | 成功 |
| -1 | `HWR_ERR_INVALID_ARGUMENT` | 空指针、非法结构大小、未知标志、负线程数、空路径等 |
| -2 | `HWR_ERR_NO_STROKES` | `stroke_count == 0` |
| -3 | `HWR_ERR_TOO_MANY_STROKES` | `stroke_count > HWR_MAX_STROKES` |
| -4 | `HWR_ERR_INVALID_STROKE` | 某笔 `points == NULL`、`point_count == 0` 或超过 512，或坐标非有限值 |
| -5 | `HWR_ERR_NO_MEMORY` | 内存分配失败 |
| -6 | `HWR_ERR_BUFFER_TOO_SMALL` | 模板查询输出缓冲区不足；`*out_stroke_count` 仍返回所需笔数 |
| -7 | `HWR_ERR_NOT_FOUND` | 模板查询找不到该字符 |
| -8 | `HWR_ERR_INTERNAL` | 内部错误（后端未就绪/模板异常） |
| -9 | `HWR_ERR_BACKEND` | ONNX Runtime 动态库无法加载、缺少 `OrtGetApiBase`、API 版本不兼容 |
| -10 | `HWR_ERR_MODEL` | 模型/字典缺失或非法、会话创建失败、模型 I/O 不符、推理失败 |

`hwr_strerror(err)` 返回英文可读说明；未知值返回 `"unknown error"`。`hwr_recognize` 失败时会把 `out` 清零。

## 4. 数据类型

```c
typedef struct hwr_point { float x; float y; } hwr_point_t;
typedef struct hwr_stroke { const hwr_point_t *points; size_t point_count; } hwr_stroke_t;

typedef struct hwr_options {
    uint32_t struct_size;    /* sizeof(hwr_options_t) 或 0 */
    uint32_t flags;          /* hwr_query_flag_t 位或 */
    int max_candidates;      /* <=0 用默认 10；>32 截断为 32 */
} hwr_options_t;

typedef struct hwr_config {
    uint32_t struct_size;    /* sizeof(hwr_config_t) 或 0 */
    const char *model_path;  /* UTF-8；NULL = 自动查找 */
    const char *dict_path;   /* UTF-8；NULL = 自动查找（有 model_path 时取其目录 dict_v6.txt） */
    const char *runtime_path;/* UTF-8；NULL = 自动查找 onnxruntime.dll */
    int intra_op_threads;    /* 0 = 运行时默认；>0 显式线程数；<0 非法 */
} hwr_config_t;

typedef struct hwr_candidate {
    char text[HWR_TEXT_CAP];
    uint32_t codepoint;
    uint32_t stroke_count;
    uint32_t matched_strokes;
    int complete;
    double distance;
    double score;
} hwr_candidate_t;

typedef struct hwr_candidates { hwr_candidate_t *items; size_t count; size_t capacity; } hwr_candidates_t;
typedef struct hwr_stats { size_t templates, total_strokes, min_strokes, max_strokes; } hwr_stats_t;
```

字段语义：

- `text`：UTF-8 单字，NUL 结尾；`codepoint`：其 Unicode 码点。
- `score`：模型置信度 0..1（对 PP-OCRv6 输出在时间维取最大值）；**不是校准后的正确概率**，可能高置信度误判。
- `distance`：恒等于 `1.0 - score`，越小越好；保留用于兼容与展示。
- `matched_strokes`：本次输入笔画数。
- `stroke_count`：候选在 3,500 个示例模板字中的笔画数；不在模板库（含繁体/扩展字）时为 0。
- `complete`：`stroke_count != 0 && stroke_count == matched_strokes`。**只是信息标签，不参与排序，也不表示识别正确。**

### 标志（`hwr_query_flag_t`）

| 名称 | 值 | 含义 |
|---|---:|---|
| `HWR_QUERY_EXACT_STROKES_ONLY` | `1u<<0` | 只保留在示例模板库中且模板笔画数等于输入笔画数的候选（等价于额外过滤 `complete==1`）；会排除模板库外的字。 |

未知标志位使 `hwr_recognize` 返回 `HWR_ERR_INVALID_ARGUMENT`。

## 5. 函数参考

### 版本与初始化

```c
const char *hwr_version(void);
const char *hwr_strerror(hwr_error_t error);
void hwr_config_init(hwr_config_t *config);
void hwr_options_init(hwr_options_t *options);
```

- `hwr_version()` 返回 `"2.0.0"`。
- `hwr_config_init` 设置 `struct_size = sizeof(hwr_config_t)`、所有路径 `NULL`、`intra_op_threads = 0`；传 `NULL` 安全。
- `hwr_options_init` 设置 `struct_size = sizeof(hwr_options_t)`、`flags = 0`、`max_candidates = 10`；传 `NULL` 安全。

### 创建与销毁

```c
hwr_engine_t *hwr_create(void);
hwr_error_t hwr_create_ex(const hwr_config_t *config, hwr_engine_t **out_engine);
void hwr_destroy(hwr_engine_t *engine);
```

- `hwr_create()`：以默认配置创建，失败返回 `NULL`（无法区分原因；GUI/CLI 需要诊断时用 `hwr_create_ex`）。
- `hwr_create_ex(config, out_engine)`：
  - `config == NULL` 或 `config->struct_size == 0` 使用默认配置；
  - `out_engine` 不能为 `NULL`；`*out_engine` 先被置 `NULL`；
  - `struct_size` 必须为 0 或 `sizeof(hwr_config_t)`，`intra_op_threads >= 0`，否则 `HWR_ERR_INVALID_ARGUMENT`；
  - 加载并校验运行库、模型、字典；成功返回 `HWR_OK`；
  - 失败返回 `HWR_ERR_BACKEND`、`HWR_ERR_MODEL`、`HWR_ERR_NO_MEMORY` 或 `HWR_ERR_INVALID_ARGUMENT`，`*out_engine == NULL`。
- 每个引擎拥有独立的 ONNX Runtime 会话与字典表；创建耗时约 0.2–0.25 s。
- `hwr_destroy(engine)` 释放全部资源；传 `NULL` 安全。必须在所有使用该引擎的线程结束后调用。

### 识别

```c
hwr_error_t hwr_recognize(const hwr_engine_t *engine, const hwr_stroke_t *strokes,
                          size_t stroke_count, const hwr_options_t *options,
                          hwr_candidates_t *out);
void hwr_candidates_free(hwr_candidates_t *candidates);
```

流程与保证：

1. `out` 先清零；`engine/strokes/out` 任一为 `NULL` 返回 `HWR_ERR_INVALID_ARGUMENT`。
2. 校验 `options`；`stroke_count` 0 → `HWR_ERR_NO_STROKES`，>24 → `HWR_ERR_TOO_MANY_STROKES`。
3. 校验每笔：`points != NULL`、`1 <= point_count <= 512`、全部坐标有限（拒绝 NaN/Inf），否则 `HWR_ERR_INVALID_STROKE`。
4. 把全部笔画渲染为归一化灰度图并执行模型，按第 6 节过滤、排序，取前 `max_candidates` 个。
5. 返回 `HWR_OK` 后 `out->items` 由库分配、`out->count` 为候选数（可能为 0，`out->items` 可为 `NULL`）。调用方必须调用 `hwr_candidates_free(&out)`；该函数把结构清零，对已释放/零结构/NULL 调用安全。
6. 候选按 `score` 降序，同分按字典类别升序；`text` 互不相同且只含 CJK 汉字。

**线程安全**：`engine` 初始化后只读；`hwr_recognize` 可在多个线程同时调用同一引擎（底层 ONNX Runtime 会话支持并发 `Run`，每次调用的临时缓冲都在各自线程栈/堆）。不要并发调用 `hwr_destroy`。

### 示例模板查询（不参与识别排序）

```c
hwr_error_t hwr_get_stats(const hwr_engine_t *engine, hwr_stats_t *out);
size_t hwr_template_count(const hwr_engine_t *engine);
const char *hwr_template_text(const hwr_engine_t *engine, size_t index);
hwr_error_t hwr_template_strokes(const hwr_engine_t *engine, const char *text,
                                 hwr_point_t *out_points, size_t max_points, size_t *out_stroke_count);
```

- `hwr_get_stats`：`templates=3500`、`total_strokes=33959`、`min_strokes=1`、`max_strokes=24`；`engine/out` 为 `NULL` 返回 `HWR_ERR_INVALID_ARGUMENT`。
- `hwr_template_count`：`engine==NULL` 返回 0。
- `hwr_template_text(engine, index)`：返回第 `index` 个模板的 UTF-8 字符（按笔画数、码点排序，索引 0 为“一”）；越界或 `engine==NULL` 返回 `NULL`。
- `hwr_template_strokes(engine, text, out_points, max_points, &stroke_count)`：读取某个字（单字 UTF-8，如 `"中"`）的模板笔画；每笔固定 `HWR_RESAMPLE_POINTS=16` 个点，**坐标已归一化到 [0,1]，x 向右、y 向下（图像坐标）**。输出按笔顺序存放，总点数 = `笔画数 × 16`。
  - `out_points == NULL` 或 `max_points` 不足：返回 `HWR_ERR_BUFFER_TOO_SMALL`，但仍设置 `*out_stroke_count` 为所需笔数。
  - 字符不在模板库（如“龘”或 ASCII）：`HWR_ERR_NOT_FOUND`。
  - `engine/text/out_stroke_count` 为 `NULL`：`HWR_ERR_INVALID_ARGUMENT`。
  - 这些模板来自 hanzi-writer-data（Arphic PL），不是 PP-OCRv6 的训练数据；用于示例、GUI/CLI 演示与确定性测试。

## 6. 运行时查找规则

### 模型与字典（自动查找）

1. 环境变量 `HWR_PPOCR_MODEL` / `HWR_PPOCR_DICT`（只设其一则另一个取同目录默认文件名；显式指定的路径不存在时直接报 `HWR_ERR_MODEL`，不再回退）。
2. `<exe目录>\models\ppocrv6\`。
3. `<exe目录>\..\..\models\ppocrv6\`、`<exe目录>\..\..\..\models\ppocrv6\`（源码树内构建布局）。
4. `<exe目录>\` 自身、`<%CD%>\models\ppocrv6\`、`<%CD%>\` 自身。
5. 编译期源码 `models/ppocrv6` 绝对路径（仅开发机有效）。

默认模型文件名 `ppocrv6_small_rec.onnx`，字典文件名 `dict_v6.txt`。两个文件必须在同一目录并同时存在。

显式配置优先级最高：若 `config.model_path` 非空，则使用它；`dict_path` 为空时取模型同目录 `dict_v6.txt`。若仅设置 `dict_path`，则模型取字典同目录 `ppocrv6_small_rec.onnx`。

### ONNX Runtime

`config.runtime_path` 非空时直接 `LoadLibraryW` 该路径；否则使用环境变量 `HWR_ORT_DLL`；否则 `LoadLibraryW(L"onnxruntime.dll")` 标准搜索；再尝试 `<exe目录>\onnxruntime.dll` 与 `<exe目录>\..\..\third_party\onnxruntime\bin\onnxruntime.dll`。加载后要求存在 `OrtGetApiBase` 且 `GetApi(ORT_API_VERSION)` 成功（当前 API 31）。

## 7. 所有权、ABI 与版本差异

- 引擎：调用方 `hwr_create`/`hwr_create_ex` 获得，`hwr_destroy` 释放。
- 输入笔画与点：调用方拥有，调用期间只读；库不保留指针。
- 输出候选：库分配，`hwr_candidates_free` 释放。
- 模板字符指针：库内静态数据，返回的 `const char *` 在引擎生命周期内有效（实际为静态常量）。
- `hwr_config_init` / `hwr_options_init` 写满整个结构，便于未来扩展；调用方需把 `struct_size` 设为 `sizeof`。

**2.0 相对 1.0 的变化**：

- 识别后端从自研模板匹配改为 PP-OCRv6 + ONNX Runtime；`hwr_recognize` 的候选排序不再按笔顺/距离。
- 新增 `HWR_ERR_BACKEND(-9)`、`HWR_ERR_MODEL(-10)`、`hwr_config_t`、`hwr_create_ex`、`hwr_config_init`；版本号 2.0.0。
- `hwr_candidate_t` 布局未变，但 `score`/`distance`/`stroke_count`/`complete` 语义按上文更新；`hwr_create` 现在需要外部运行时文件，不再保证仅靠内置模板即可识别。
- `HWR_QUERY_EXACT_STROKES_ONLY` 仍保留为笔画数过滤。
- 旧程序应使用 2.0 头文件重新编译；不要混用 1.0 头文件与 2.0 库。

## 8. 常见问题

**为什么 `hwr_create` 返回 NULL？**  
用 `hwr_create_ex(NULL, &engine)` 看错误码：-9 检查 `onnxruntime.dll` 与位数/版本；-10 检查 `models\ppocrv6\` 两个文件是否存在、是否被环境变量指向错误位置。exe 所在目录必须能读到这些文件（不要只拷贝 exe）。

**可以把模型放在任意目录吗？**  
可以：用 `hwr_config_t.model_path/dict_path` 传 UTF-8 绝对路径，或设置 `HWR_PPOCR_MODEL`/`HWR_PPOCR_DICT`。

**怎样提高候选里正确字靠前？**  
当前直接返回模型概率排序；可以尝试换更大的兼容模型（如果字典与类别数匹配），或在上层结合常用字/语言模型重排（本库未内置）。

**score 为什么有 100.0%？**  
模型对清晰模板输入的 softmax 超过 99.95%，显示为 100.0%；其余候选常被压到 0.0%。这是模型原始输出，不代表经过校准的统计正确率。

**平台支持？**  
当前仅实现并验证 Windows x64 的动态加载（UCRT64 GCC 构建）。其他平台需在 `src/hwr_ort.c` 中补充运行时加载；非 Windows 构建目前 `hwr_create_ex` 返回 `HWR_ERR_BACKEND`。
