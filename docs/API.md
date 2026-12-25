# pinyin9 C 接口文档

版本：1.0.0 · 头文件：`include/pinyin9.h` · 语言：C11（C++ 可通过 `extern "C"` 包含）

## 1. 快速接入

```c
#include "pinyin9.h"

pinyin9_t *engine = pinyin9_create();
pinyin9_candidates_t out = {0};
pinyin9_error_t err = pinyin9_query(engine, "9466", NULL, &out);
if (err == PY9_OK) {
    for (size_t i = 0; i < out.count; ++i) {
        printf("%s [%s]\n", out.items[i].text, out.items[i].digits);
    }
    if (out.count > 0) pinyin9_commit(engine, out.items[0].text);
}
pinyin9_candidates_free(&out);
pinyin9_destroy(engine);
```

链接：UCRT64 GCC 使用 `-Iinclude` 与 `build/ucrt64/libpinyin9.a`（无额外链接库；数学函数在 libc 中）；MSVC 使用 `pinyin9.lib`。公开头文件只依赖 `<stddef.h>`、`<stdint.h>`。

## 2. 常量

| 宏 | 值 | 含义 |
|---|---:|---|
| `PINYIN9_VERSION_MAJOR` / `MINOR` / `PATCH` | 1 / 0 / 0 | 语义化版本 |
| `PINYIN9_VERSION_STRING` | `"1.0.0"` | 运行期版本字符串 |
| `PY9_MAX_INPUT_DIGITS` | 64 | 有效数字最大位数（分隔符忽略） |
| `PY9_MAX_CANDIDATES` | 64 | 单次最多返回候选数 |
| `PY9_TEXT_CAP` | 256 | 候选 `text` 字节容量（含 NUL） |
| `PY9_PINYIN_CAP` | 512 | 候选 `pinyin` 字节容量（含 NUL） |
| `PY9_DIGITS_CAP` | 128 | 候选 `digits` 字节容量（含 NUL） |

## 3. 错误码 `pinyin9_error_t`

成功为 0，失败为负数；错误码是 ABI 的一部分。

| 值 | 名称 | 触发场景 |
|---:|---|---|
| 0 | `PY9_OK` | 成功 |
| −1 | `PY9_ERR_INVALID_ARGUMENT` | 必需的指针为 `NULL`；选项 `struct_size` 非 0 且不等于 `sizeof(pinyin9_query_options_t)`；flags 含未知位；`commit` 文本为空或 ≥256 字节；`get_stats` 输出为空 |
| −2 | `PY9_ERR_INVALID_DIGIT` | 查询输入含 `2-9`、ASCII 空白、`'` 以外的字符 |
| −3 | `PY9_ERR_INPUT_TOO_LONG` | 有效数字超过 64 位 |
| −4 | `PY9_ERR_NO_MEMORY` | 内存分配失败 |
| −5 | `PY9_ERR_INVALID_PINYIN` | `pinyin9_pinyin_to_digits` 输入为空或含非法字符 |
| −6 | `PY9_ERR_BUFFER_TOO_SMALL` | `pinyin9_pinyin_to_digits` 输出容量不足（不足时会把 `out[0]` 置 NUL，前提是容量大于 0） |
| −7 | `PY9_ERR_INTERNAL` | 内置词库/索引异常（通常只在构建数据损坏时出现） |

所有失败（包括输入校验失败）都不会泄漏内存；`pinyin9_query` / `pinyin9_predict` 失败时若 `out != NULL` 则 `out` 已清零。

## 4. 候选类别 `pinyin9_candidate_kind_t`

| 值 | 名称 | 含义 | `digits` 语义 |
|---:|---|---|---|
| 0 | `PY9_CAND_EXACT` | 输入数字串被完整解析（词库整词、单字或组句） | 与规范化输入相等 |
| 1 | `PY9_CAND_COMPLETION` | 智能补齐：尾部的音节/整词被扩展 | 补全后的完整数字串，以输入为前缀 |
| 2 | `PY9_CAND_FUZZY` | 纠错回退：输入做一次增/删/改后完整命中 | 更正后的完整数字串，与输入编辑距离为 1 |
| 3 | `PY9_CAND_PREDICTION` | 空输入时的下一词预测或起始推荐 | 该预测词自身的数字串 |

结果按 `score` 降序；`score` 相同按层级（EXACT/PREDICTION → COMPLETION → FUZZY）再按文本字节序。`score` 为内部排序分，其数值不保证跨版本稳定，不应作为业务语义使用。

## 5. 查询标志 `pinyin9_query_flag_t`

可按位或；未列出的位返回 `PY9_ERR_INVALID_ARGUMENT`。

| 名称 | 值 | 作用 |
|---|---:|---|
| `PY9_QUERY_NO_COMPLETION` | `1u << 0` | 关闭尾部补齐，只返回完整匹配（以及符合触发条件的纠错） |
| `PY9_QUERY_NO_FUZZY` | `1u << 1` | 关闭编辑距离 1 纠错；优先级高于 `FORCE_FUZZY` |
| `PY9_QUERY_FORCE_FUZZY` | `1u << 2` | 即使已有高置信结果，也追加纠错候选；纠错带 2.5 罚分按统一得分排序 |
| `PY9_QUERY_NO_PREDICTION` | `1u << 3` | 空输入时不返回预测/起始推荐（直接得到 0 个候选） |

## 6. 查询选项 `pinyin9_query_options_t`

```c
typedef struct pinyin9_query_options {
    uint32_t struct_size;
    uint32_t flags;
    int max_candidates;
    int beam_width;
    int fuzzy_min_exact;
} pinyin9_query_options_t;
```

| 字段 | 默认（`pinyin9_query_options_init`） | 取值规则 |
|---|---:|---|
| `struct_size` | `sizeof(pinyin9_query_options_t)` | 必须为当前大小；为 0 也接受（按当前版本解释）；其它值报 `INVALID_ARGUMENT` |
| `flags` | 0 | `pinyin9_query_flag_t` 按位或；未知位报错 |
| `max_candidates` | 20 | `<= 0` 用默认 20；大于 64 按 64 截断；实际可能少于上限 |
| `beam_width` | 24 | `<= 0` 用默认 24；正数限制到 4–64 |
| `fuzzy_min_exact` | 6 | 负数用默认 6；0 等价于阈值 1（仅没有 EXACT 时才考虑纠错）；仅当同时没有高置信精确结果（最佳 EXACT `score < −22.0`）时触发 |

`options == NULL` 等价于默认选项。也可以把 `pinyin9_query_options_t` 清零后传指针：此时 `struct_size=0` 被接受，但 `fuzzy_min_exact=0` 被解释为“仅无精确时纠错”，其它零字段取默认。推荐始终用 `pinyin9_query_options_init` 后按需改字段。

## 7. 结果数据结构

### 7.1 `pinyin9_candidate_t`

```c
typedef struct pinyin9_candidate {
    char text[256];
    char pinyin[512];
    char digits[128];
    pinyin9_candidate_kind_t kind;
    int correction_distance;
    double score;
} pinyin9_candidate_t;
```

| 字段 | 含义 |
|---|---|
| `text` | 中文候选，UTF‑8，NUL 结尾；可能为词、单字、补齐词或组句 |
| `pinyin` | 无调小写拼音，音节用单个空格分隔；`ü` 写作 `v`；例如 `xi an`、`zhong guo` |
| `digits` | 候选自身的完整 2–9 数字串，不是用户原始输入；补齐/纠错时与输入不同 |
| `kind` | 候选类别，见第 4 节 |
| `correction_distance` | `FUZZY` 为 1；其它类别为 0 |
| `score` | 内部排序分，越大越靠前；仅调试/展示参考，不保证跨版本稳定 |

`text`、`pinyin`、`digits` 均保证在缓冲区内 NUL 结尾。结构体较大（约 900 字节），如果只需保留一个候选的上屏文本，请复制 `text` 字符串而不是长期持有指向 `items` 的指针（`pinyin9_candidates_free` 后即失效）。

### 7.2 `pinyin9_candidates_t`

```c
typedef struct pinyin9_candidates {
    pinyin9_candidate_t *items;
    size_t count;
    size_t capacity;
} pinyin9_candidates_t;
```

- 调用前应零初始化（`pinyin9_candidates_t out = {0};`）或传入已经释放/清零的结构。
- 查询成功时 `items` 由 API 分配、`count` 为实际候选数；`capacity` 是分配容量（当前实现等于 `count`）。
- 无候选时 `items == NULL`、`count == 0`，仍返回 `PY9_OK`。
- 用完后必须调用 `pinyin9_candidates_free(&out)`；重复释放同一结构安全（会清零），`free(NULL)` 安全。
- 不要把未释放的非空旧 `out` 直接传给下一次查询：函数入口会清零结构，旧指针会丢失导致调用方内存泄漏。

### 7.3 `pinyin9_stats_t`

| 字段 | 含义 |
|---|---|
| `entries` | 词条总数（同字多音分别计） |
| `characters` | 单字词条数 |
| `words` | 多字词条数（`entries - characters`） |
| `trie_nodes` | 数字 Trie 节点数（含根） |
| `user_words` | 当前用户词频表条数 |
| `user_bigrams` | 当前用户二元词对数 |

## 8. 函数参考

### `const char *pinyin9_version(void)`

返回静态版本字符串，当前为 `"1.0.0"`。调用方不要释放。

### `const char *pinyin9_strerror(pinyin9_error_t error)`

返回英文错误说明的静态常量；未知错误码返回 `"unknown error"`。

### `const char *pinyin9_candidate_kind_name(pinyin9_candidate_kind_t kind)`

返回 `"exact"` / `"completion"` / `"fuzzy"` / `"prediction"`；未知值返回 `"unknown"`。

### `int pinyin9_letter_to_digit(char letter)`

把 `A–Z`/`a–z` 映射到 2–9；`t/u/v → 8`；非法字母或非字母返回 −1。例：`pinyin9_letter_to_digit('S') == 7`。

### `pinyin9_error_t pinyin9_pinyin_to_digits(const char *pinyin, char *out, size_t out_size)`

把无调拼音转成数字串。忽略空白与撇号，不修改输入；字母大小写不敏感。

- `pinyin == NULL` 或 `out == NULL` → `PY9_ERR_INVALID_ARGUMENT`。
- 输入没有字母或含非 ASCII 字母/空白/撇号 → `PY9_ERR_INVALID_PINYIN`（`ü` 不直接接受，写 `v`）。
- `out_size` 是 `out` 的字节容量；结果长度 +1 超过容量 → `PY9_ERR_BUFFER_TOO_SMALL`（若 `out_size > 0`，`out[0]` 置 NUL）。
- 成功写 NUL 结尾数字串并返回 `PY9_OK`。

例：`"zhong guo" → "94664486"`，`"Xi'an" → "9426"`，`"lv" → "58"`。

### `pinyin9_t *pinyin9_create(void)`

分配引擎实例，装载编译进库的词库、建立 Trie/索引与空的用户模型。失败返回 `NULL`（通常为内存不足，或内嵌词库/索引损坏）。每个实例独立，不共享可变状态。无需先调用其它函数。

### `void pinyin9_destroy(pinyin9_t *engine)`

释放实例拥有的词库、索引、用户模型与结构本身。`engine == NULL` 安全。调用后指针失效；同一实例不要销毁两次。

### `void pinyin9_query_options_init(pinyin9_query_options_t *options)`

把结构填为默认选项：`struct_size = sizeof(...)`、`flags = 0`、`max_candidates = 20`、`beam_width = 24`、`fuzzy_min_exact = 6`。`options == NULL` 时什么也不做。

### `pinyin9_error_t pinyin9_query(const pinyin9_t *engine, const char *input, const pinyin9_query_options_t *options, pinyin9_candidates_t *out)`

**查询候选的核心函数，不修改引擎状态。**

参数：

- `engine`：由 `pinyin9_create` 创建的实例，不可为 NULL。
- `input`：NUL 结尾的数字串；仅 `2–9`、ASCII 空白、撇号 `'` 被接受，分隔符忽略。最长 64 个有效数字。不可为 NULL。
- `options`：可选查询选项，`NULL` 使用默认值。
- `out`：输出候选；不可为 NULL，调用前应零初始化或已释放。

行为：

- 校验失败时清零 `out` 并返回错误码。
- 规范化后为空：返回上下文预测/起始推荐（`PY9_CAND_PREDICTION`）；设置 `PY9_QUERY_NO_PREDICTION` 时返回 `PY9_OK` 且 0 个候选。
- 非空：分层 DP 生成精确与补齐候选；无高置信精确结果且精确数不足时追加纠错候选；统一排序后截断 `max_candidates`。
- 成功即使没有任何候选也返回 `PY9_OK`；调用方检查 `out.count`。
- 候选 `text` 唯一（按文本去重）。

返回：`PY9_OK`、`PY9_ERR_INVALID_ARGUMENT`、`PY9_ERR_INVALID_DIGIT`、`PY9_ERR_INPUT_TOO_LONG`、`PY9_ERR_NO_MEMORY`、`PY9_ERR_INTERNAL`。

示例：

```c
pinyin9_candidates_t out = {0};
pinyin9_query_options_t options;
pinyin9_query_options_init(&options);
options.max_candidates = 8;
options.flags = PY9_QUERY_FORCE_FUZZY;
if (pinyin9_query(engine, "64426", &options, &out) == PY9_OK) {
    for (size_t i = 0; i < out.count; ++i) {
        printf("%zu %s %s %s\n", i + 1, out.items[i].text,
               pinyin9_candidate_kind_name(out.items[i].kind), out.items[i].digits);
    }
    pinyin9_candidates_free(&out);
}
```

### `pinyin9_error_t pinyin9_predict(const pinyin9_t *engine, pinyin9_candidates_t *out)`

等价于 `pinyin9_query(engine, "", NULL, out)`：返回当前上下文的下一词预测；无上下文时返回用户词频靠前的词与起始推荐。`engine` 或 `out` 为 NULL 返回 `PY9_ERR_INVALID_ARGUMENT` 并尽可能清零 `out`。成功返回 `PY9_OK`，`out` 由调用方释放。

### `void pinyin9_candidates_free(pinyin9_candidates_t *candidates)`

释放 `items` 并清零结构（`items=NULL,count=0,capacity=0`）。`candidates == NULL` 或已经释放过的结构安全。

### `pinyin9_error_t pinyin9_commit(pinyin9_t *engine, const char *text)`

把已上屏文本提交给用户模型，更新排序与上下文。

- `engine == NULL`、`text == NULL`、空串或 `strlen(text) >= 256` → `PY9_ERR_INVALID_ARGUMENT`。
- 要求调用方传 UTF‑8 文本；实现只检查长度，不验证 UTF‑8 合法性。
- 成功：把 `(last_word, text)` 二元计数加 1（如已有上次文本）；`text` 的用户词频 boost 加 0.8（封顶 4.0，新词 0.8）；设置 `last_word = text`。
- 用户词表/二元表各上限 256；满时按设计文档规则淘汰/丢弃；失败仅可能因新增时内存分配失败，返回 `PY9_ERR_NO_MEMORY` 且不进行部分更新。
- 重复上屏同一词会增强它；要清除上下文用 `pinyin9_reset_context`，要清除全部学习用 `pinyin9_clear_user_model`。

### `pinyin9_error_t pinyin9_reset_context(pinyin9_t *engine)`

清空 `last_word`，使后续预测与候选加分不再参考上次上屏；保留用户词频/二元计数。`engine == NULL` 返回 `PY9_ERR_INVALID_ARGUMENT`。

### `pinyin9_error_t pinyin9_clear_user_model(pinyin9_t *engine)`

释放并清空用户词频表、用户二元表，并清空 `last_word`，回到冷启动状态。不影响静态词库。`engine == NULL` 返回 `PY9_ERR_INVALID_ARGUMENT`。

### `pinyin9_error_t pinyin9_get_stats(const pinyin9_t *engine, pinyin9_stats_t *out)`

读取词库与用户模型统计。任一指针为 NULL 返回 `PY9_ERR_INVALID_ARGUMENT`；成功写满 `out` 并返回 `PY9_OK`。该函数只读。

## 9. 典型调用模式

### 9.1 一次按键循环（输入法前端）

1. 用户按数字键：拼出当前数字串，调用 `pinyin9_query(engine, digits, &options, &out)`。
2. 展示 `out.items` 的 `text` 与类别徽标（补齐/纠错/预测）。
3. 用户选第 k 个候选：取 `out.items[k].text`，调用 `pinyin9_commit(engine, text)` 上屏；还要继续输入就清空数字串。
4. 释放候选：`pinyin9_candidates_free(&out)`。
5. 用户清空当前输入或点候选栏外：`pinyin9_reset_context` 由宿主按产品语义决定是否调用；它只清上下文，不等同于清空学习。

### 9.2 使用上下文预测

```c
pinyin9_commit(engine, "你好");
pinyin9_candidates_t next = {0};
pinyin9_predict(engine, &next);       /* next.items[0].text == "吗" */
if (next.count > 0) {
    char chosen[PY9_TEXT_CAP];
    strcpy(chosen, next.items[0].text);
    pinyin9_candidates_free(&next);
    pinyin9_commit(engine, chosen);    /* 上屏预测词，并学习“你好→吗” */
}
/* 不想要上下文参考时 */
pinyin9_reset_context(engine);
```

注意：`pinyin9_predict` 之后再 `pinyin9_commit` 同一个候选时，不要把 `next.items[0].text` 的指针留到释放后；先复制文本（如上面示例）。

### 9.3 只要完整匹配 / 强制纠错

```c
pinyin9_query_options_t o;
pinyin9_query_options_init(&o);
o.flags = PY9_QUERY_NO_COMPLETION;                 /* 不要补齐 */
o.flags = PY9_QUERY_NO_COMPLETION | PY9_QUERY_NO_FUZZY; /* 也不要纠错 */
o.flags = PY9_QUERY_FORCE_FUZZY;                    /* 正常结果之外强制追加纠错 */
```

## 10. 线程安全与生命周期

| 场景 | 是否安全 |
|---|---|
| 多个线程同时对**同一实例**调用 `pinyin9_query`/`pinyin9_predict`/`pinyin9_get_stats` | 安全（只读；无内部写缓存） |
| 一个线程调用 `commit`/`reset_context`/`clear_user_model`，同时另一线程调用任意函数 | 不安全；需调用方加锁或分时 |
| 不同线程操作**不同实例** | 安全（无全局可变状态） |
| 多个线程同时释放同一个 `pinyin9_candidates_t` | 不安全；结果对象由调用线程独占 |
| `pinyin9_destroy(engine)` 与任何其它使用该 `engine` 的调用并发 | 不安全 |

若需要同实例的线程安全封装，推荐在应用层为每个实例配一把互斥锁，把所有 API 调用（包括只读查询）放在锁内。

## 11. ABI 与版本

- 公开 API 前缀 `pinyin9_`/`PY9_`；内部类型与函数以 `pinyin9_internal.h` 为界不对外保证。
- 版本字段可按语义化版本理解：补丁版不改变 ABI；次版本只追加符号/枚举值；主版本才允许破坏性 ABI 变更。
- `pinyin9_query_options_t` 以 `struct_size` 做前向兼容检查；调用方传入其它尺寸会被拒绝，因此跨大版本升级需重新编译。
- 候选结构体使用固定缓冲，`sizeof(pinyin9_candidate_t)` 以头文件为准；不要用旧头文件解释新库返回的内存。
- 当前构建默认静态库；Windows 下未配置 DLL 导出宏，不承诺 `BUILD_SHARED_LIBS=ON` 的 ABI 用法。

## 12. 完整示例程序

```c
#include "pinyin9.h"
#include <stdio.h>
#include <string.h>

static void show(const pinyin9_candidates_t *out) {
    for (size_t i = 0; i < out->count; ++i) {
        printf("%2zu. %-14s %-10s %-11s %s\n", i + 1, out->items[i].text,
               out->items[i].pinyin, out->items[i].digits,
               pinyin9_candidate_kind_name(out->items[i].kind));
    }
}

int main(void) {
    pinyin9_t *engine = pinyin9_create();
    pinyin9_candidates_t out = {0};
    pinyin9_query_options_t options;
    if (!engine) return 1;
    pinyin9_query_options_init(&options);
    options.max_candidates = 6;

    printf("--- 9466 completion ---\n");
    if (pinyin9_query(engine, "9466", &options, &out) == PY9_OK) {
        show(&out);
        pinyin9_candidates_free(&out);
    }

    printf("--- 64427 fuzzy ---\n");
    if (pinyin9_query(engine, "64427", &options, &out) == PY9_OK) {
        show(&out);
        if (out.count > 0) {
            char chosen[PY9_TEXT_CAP];
            memcpy(chosen, out.items[0].text, strlen(out.items[0].text) + 1);
            pinyin9_candidates_free(&out);
            pinyin9_commit(engine, chosen);
        }
    } else {
        pinyin9_candidates_free(&out);
    }

    printf("--- after 你好: 62 ---\n");
    if (pinyin9_query(engine, "62", &options, &out) == PY9_OK) {
        show(&out);
        pinyin9_candidates_free(&out);
    }
    pinyin9_destroy(engine);
    return 0;
}
```

UCRT64 编译并运行（在项目根目录）：

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
gcc -std=c11 -O2 -Iinclude examples\quickstart.c build\ucrt64\libpinyin9.a -o build\ucrt64\pinyin9_quickstart.exe
.\build\ucrt64\pinyin9_quickstart.exe
```

## 13. 常见接口问题

- **忘记释放候选**：`out` 不是栈上数组，`items` 由 API 分配；必须 `pinyin9_candidates_free`。
- **释放后使用**：`items[i].text` 在 `pinyin9_candidates_free` 后失效，需要保留就复制到自己的缓冲区。
- **把 `digits` 当作用户输入**：补齐/纠错候选的 `digits` 是补全/更正后的目标串；需要展示用户输入请保留原始 `input` 字符串。
- **用 `score` 做业务判断**：它只用于排序调试；类别请使用 `kind`、`correction_distance`。
- **把 `pinyin9_query` 的 `out` 直接复用而不释放**：会泄漏上一轮结果；要么先 free，要么每轮用新的零初始化局部变量。
