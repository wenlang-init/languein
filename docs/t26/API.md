# t26 C 接口文档

版本：1.0.0 · 头文件：`include/t26.h` · 语言：C11（C++ 可通过 `extern "C"` 包含）

## 1. 快速接入

```c
#include "t26.h"

t26_engine_t *engine = t26_create();
t26_candidates_t out = {0};
t26_error_t err = t26_query(engine, "zhongguo", NULL, &out);
if (err == T26_OK) {
    for (size_t i = 0; i < out.count; ++i) {
        printf("%s [%s] %s\n", out.items[i].text, out.items[i].keys,
               t26_candidate_kind_name(out.items[i].kind));
    }
    if (out.count > 0) t26_commit(engine, out.items[0].text);
}
t26_candidates_free(&out);
t26_destroy(engine);
```

链接：UCRT64 GCC 使用 `-Iinclude` 与 `build/ucrt64/libt26.a`（非 Windows 平台还需 `-lm`）；MSVC 使用 `t26.lib`。公开头文件只依赖 `<stddef.h>`、`<stdint.h>`。CMake 目标 `t26::t26`。

## 2. 常量

| 宏 | 值 | 含义 |
|---|---:|---|
| `T26_VERSION_MAJOR` / `MINOR` / `PATCH` | 1 / 0 / 0 | 语义化版本 |
| `T26_VERSION_STRING` | `"1.0.0"` | 运行期版本字符串 |
| `T26_MAX_INPUT_LETTERS` | 64 | 有效字母最大个数（空白/撇号不计） |
| `T26_MAX_CANDIDATES` | 64 | 单次最多返回候选数 |
| `T26_TEXT_CAP` | 256 | 候选 `text` 字节容量（含 NUL） |
| `T26_PINYIN_CAP` | 512 | 候选 `pinyin` 字节容量（含 NUL） |
| `T26_KEYS_CAP` | 128 | 候选 `keys` 字节容量（含 NUL） |
| `T26_INITIALS_CAP` | 128 | 候选 `initials` 字节容量（含 NUL） |

## 3. 错误码 `t26_error_t`

成功为 0，失败为负数；错误码是 ABI 的一部分。

| 值 | 名称 | 触发场景 |
|---:|---|---|
| 0 | `T26_OK` | 成功（无候选也算成功） |
| −1 | `T26_ERR_INVALID_ARGUMENT` | 必需指针为 NULL；选项 `struct_size` 非 0 且不等于 `sizeof(t26_query_options_t)`；flags 含未知位；`commit` 文本为空或 ≥256 字节 |
| −2 | `T26_ERR_INVALID_LETTER` | 输入含 `a–z`/`A–Z`、ASCII 空白、`'` 以外的字符 |
| −3 | `T26_ERR_INPUT_TOO_LONG` | 有效字母超过 64 个 |
| −4 | `T26_ERR_NO_MEMORY` | 内存分配失败 |
| −5 | `T26_ERR_INTERNAL` | 内置词库/形态索引异常（通常只在构建数据损坏时出现） |

所有失败（包括输入校验失败）都不会泄漏内存；`t26_query` / `t26_predict` 失败时若 `out != NULL` 则 `out` 已清零。

## 4. 候选类别 `t26_candidate_kind_t`

| 值 | 名称 | 含义 | `keys` 语义 |
|---:|---|---|---|
| 0 | `T26_CAND_EXACT` | 输入字母串被一个或多个形态完整覆盖（全拼/简拼/混拼或组句） | 与规范化输入字母串相等（如 `zg`、`zhongg`） |
| 1 | `T26_CAND_COMPLETION` | 智能补齐：输入是最后一个形态的严格前缀 | 补全后的完整键序列（如输入 `zhonggu` → `zhongguo`） |
| 2 | `T26_CAND_FUZZY` | 纠错回退：输入做一次增/删/改后命中完整全拼形态 | 更正后的完整全拼码（如 `zhonhguo` → `zhongguo`） |
| 3 | `T26_CAND_PREDICTION` | 空输入时的下一词预测或起始推荐 | 该预测词最优读音的完整全拼码 |

结果按 `score` 降序；`score` 相同按层级（EXACT/PREDICTION → COMPLETION → FUZZY）再按文本字节序。`score` 为内部排序分，其数值不保证跨版本稳定，不应作为业务语义使用。

## 5. 查询标志 `t26_query_flag_t`

可按位或；未列出的位返回 `T26_ERR_INVALID_ARGUMENT`。

| 名称 | 值 | 作用 |
|---|---:|---|
| `T26_QUERY_NO_COMPLETION` | `1u << 0` | 关闭尾部补齐，只返回完整匹配（以及符合触发条件的纠错） |
| `T26_QUERY_NO_ABBREVIATION` | `1u << 1` | 关闭简拼/混拼形态，只允许完整全拼（精确或全拼前缀补齐） |
| `T26_QUERY_NO_FUZZY` | `1u << 2` | 关闭编辑距离 1 纠错；优先级高于 `FORCE_FUZZY` |
| `T26_QUERY_FORCE_FUZZY` | `1u << 3` | 即使已有高置信结果也追加纠错候选；纠错带 2.5 罚分按统一得分排序 |
| `T26_QUERY_NO_PREDICTION` | `1u << 4` | 空输入时不返回预测/起始推荐（得到 0 个候选） |

## 6. 查询选项 `t26_query_options_t`

```c
typedef struct t26_query_options {
    uint32_t struct_size;
    uint32_t flags;
    int max_candidates;
    int beam_width;
    int fuzzy_min_exact;
} t26_query_options_t;
```

| 字段 | 默认（`t26_query_options_init`） | 取值规则 |
|---|---:|---|
| `struct_size` | `sizeof(t26_query_options_t)` | 必须为当前大小；为 0 也接受（按当前版本解释）；其它值报 `INVALID_ARGUMENT` |
| `flags` | 0 | `t26_query_flag_t` 按位或；未知位报错 |
| `max_candidates` | 20 | `<= 0` 用默认 20；大于 64 按 64 截断；实际可能少于上限 |
| `beam_width` | 24 | `<= 0` 用默认 24；正数限制到 4–64 |
| `fuzzy_min_exact` | 6 | 负数用默认 6；0 等价阈值 1。仅当存在 EXACT、最佳 EXACT 得分 < −22.0、最佳非简拼 EXACT 得分 < −32.0，且（EXACT 数 < 该阈值 或 最佳 EXACT < −26.0）时触发纠错；候选池为空时也会触发 |

`options == NULL` 等价于默认选项。也可以把结构清零后传指针：`struct_size=0` 被接受，但 `fuzzy_min_exact=0` 被解释为“阈值 1”，其它零字段取默认。推荐始终用 `t26_query_options_init` 后按需改字段。

## 7. 结果数据结构

### 7.1 `t26_candidate_t`

```c
typedef struct t26_candidate {
    char text[256];
    char pinyin[512];
    char keys[128];
    char initials[128];
    t26_candidate_kind_t kind;
    int correction_distance;
    int abbreviated;
    double score;
} t26_candidate_t;
```

| 字段 | 含义 |
|---|---|
| `text` | 中文候选，UTF‑8，NUL 结尾；可能为词、单字、补齐词或组句 |
| `pinyin` | 完整无调小写拼音，音节用单个空格分隔；`ü` 写作 `v`；例如 `xi an`、`zhong guo` |
| `keys` | 产生该候选使用的完整 T26 键序列（全拼/简拼/混拼；补齐/纠错时为补全/更正后的键序列），不是用户原始输入 |
| `initials` | 完整拼音的逐音节首字母，例如“中国”为 `zg`、“我爱你”为 `wan` |
| `kind` | 候选类别，见第 4 节 |
| `correction_distance` | `FUZZY` 为 1；其它类别为 0 |
| `abbreviated` | 是否使用了简拼/混拼：`keys` 中至少一个音节只输入了首字母则为 1，否则为 0。PREDICTION 候选恒为 0 |
| `score` | 内部排序分，越大越靠前；仅调试/展示参考，不保证跨版本稳定 |

各字段均保证在缓冲区内 NUL 结尾。结构体较大（1,048 字节），只需保留上屏文本时请复制 `text`，不要长期持有 `items` 指针（`t26_candidates_free` 后失效）。

示例（输入 `zhongg`）：

```text
text="中国"  pinyin="zhong guo"  keys="zhongg"  initials="zg"  kind=EXACT  abbreviated=1
```

### 7.2 `t26_candidates_t`

```c
typedef struct t26_candidates {
    t26_candidate_t *items;
    size_t count;
    size_t capacity;
} t26_candidates_t;
```

- 调用前应零初始化（`t26_candidates_t out = {0};`）或传入已释放/清零的结构。
- 成功时 `items` 由 API 分配、`count` 为实际候选数；`capacity` 当前等于 `count`。
- 无候选时 `items == NULL`、`count == 0`，仍返回 `T26_OK`。
- 用完后必须 `t26_candidates_free(&out)`；重复释放安全（清零），`free(NULL)` 安全。
- 不要把未释放的非空旧 `out` 直接传给下一次查询：函数入口会清零结构，旧指针会丢失导致泄漏。

### 7.3 `t26_stats_t`

| 字段 | 含义 |
|---|---|
| `entries` | 词条总数（同字多音分别计） |
| `characters` | 单字词条数 |
| `words` | 多字词条数（`entries - characters`） |
| `forms` | 全拼/简拼/混拼形态总数 |
| `trie_nodes` | 形态 Trie 节点数（含根） |
| `user_words` | 当前用户词频表条数 |
| `user_bigrams` | 当前用户二元词对数 |

## 8. 函数参考

### `const char *t26_version(void)`

返回静态版本字符串，当前 `"1.0.0"`。不要释放。

### `const char *t26_strerror(t26_error_t error)`

返回英文错误说明的静态常量；未知错误码返回 `"unknown error"`。

### `const char *t26_candidate_kind_name(t26_candidate_kind_t kind)`

返回 `"exact"` / `"completion"` / `"fuzzy"` / `"prediction"`；未知值返回 `"unknown"`。

### `t26_engine_t *t26_create(void)`

分配实例，解析内嵌词库、生成全部全拼/简拼/混拼形态并建立 Trie/exact/subtree 索引，初始化空用户模型。失败返回 `NULL`（内存不足或数据/索引异常）。每实例独立，无全局可变状态。本机实测创建+销毁约 102ms（Release，3 次平均）。

### `void t26_destroy(t26_engine_t *engine)`

释放实例拥有的词条、形态、Trie、索引池、用户模型与结构本身。`engine == NULL` 安全。调用后指针失效；不要重复销毁同一实例。

### `void t26_query_options_init(t26_query_options_t *options)`

填充默认选项：`struct_size = sizeof(...)`、`flags = 0`、`max_candidates = 20`、`beam_width = 24`、`fuzzy_min_exact = 6`。`options == NULL` 时什么也不做。

### `t26_error_t t26_query(const t26_engine_t *engine, const char *input, const t26_query_options_t *options, t26_candidates_t *out)`

**查询候选的核心函数，不修改引擎状态。**

参数：

- `engine`：`t26_create` 返回的实例，不可为 NULL。
- `input`：NUL 结尾的字母串；只接受 ASCII 字母（大小写不敏感）、ASCII 空白、撇号 `'`。最长 64 个有效字母。不可为 NULL。空白/撇号作为音节边界提示（见设计文档第 3 节）。
- `options`：可选查询选项，NULL 使用默认值。
- `out`：输出候选；不可为 NULL，调用前应零初始化或已释放。

行为：

- 校验失败时清零 `out` 并返回错误码。
- 规范化后为空：返回上下文预测/起始推荐（`T26_CAND_PREDICTION`）；设置 `NO_PREDICTION` 时返回 `T26_OK` 且 0 个候选。
- 非空：分层 DP 生成精确（全拼/简拼/混拼）与尾部补齐候选；符合 5.3 节条件时追加编辑距离 1 的全拼纠错候选；统一排序后截断 `max_candidates`。
- 成功即使无候选也返回 `T26_OK`；调用方检查 `out.count`。
- 候选 `text` 唯一（按文本去重）。

返回：`T26_OK`、`T26_ERR_INVALID_ARGUMENT`、`T26_ERR_INVALID_LETTER`、`T26_ERR_INPUT_TOO_LONG`、`T26_ERR_NO_MEMORY`、`T26_ERR_INTERNAL`。

示例：

```c
t26_candidates_t out = {0};
t26_query_options_t options;
t26_query_options_init(&options);
options.max_candidates = 8;
options.flags = T26_QUERY_FORCE_FUZZY;
if (t26_query(engine, "zhonggu", &options, &out) == T26_OK) {
    for (size_t i = 0; i < out.count; ++i) {
        printf("%zu %s keys=%s pinyin=%s %s%s\n", i + 1, out.items[i].text,
               out.items[i].keys, out.items[i].pinyin,
               t26_candidate_kind_name(out.items[i].kind),
               out.items[i].abbreviated ? " (abbr)" : "");
    }
    t26_candidates_free(&out);
}
```

### `t26_error_t t26_predict(const t26_engine_t *engine, t26_candidates_t *out)`

等价于 `t26_query(engine, "", NULL, out)`：返回当前上下文的下一词预测；无上下文时返回用户词频靠前的词与起始推荐。`engine` 或 `out` 为 NULL 返回 `T26_ERR_INVALID_ARGUMENT` 并尽可能清零 `out`。成功返回 `T26_OK`，`out` 由调用方释放。

### `void t26_candidates_free(t26_candidates_t *candidates)`

释放 `items` 并清零结构（`items=NULL,count=0,capacity=0`）。`candidates == NULL` 或已经释放过的结构安全。

### `t26_error_t t26_commit(t26_engine_t *engine, const char *text)`

提交已上屏文本给用户模型。

- `engine == NULL`、`text == NULL`、空串或 `strlen(text) >= 256` → `T26_ERR_INVALID_ARGUMENT`。
- 要求调用方传 UTF‑8 文本；实现只检查长度，不验证 UTF‑8 合法性。
- 成功：若 `last_word` 非空，把 `(last_word, text)` 二元计数 +1；`text` 的用户词频 boost 加 0.8（封顶 4.0，新词 0.8）；`last_word = text`。
- 用户词表/二元表各上限 256；满时按设计文档规则淘汰/丢弃；新增时内存分配失败返回 `T26_ERR_NO_MEMORY` 且不进行部分更新。
- 重复上屏同一词会增强它；清上下文用 `t26_reset_context`，清全部学习用 `t26_clear_user_model`。

### `t26_error_t t26_reset_context(t26_engine_t *engine)`

清空 `last_word`，后续预测与候选加分不再参考上次上屏；保留用户词频/二元计数。`engine == NULL` 返回 `T26_ERR_INVALID_ARGUMENT`。

### `t26_error_t t26_clear_user_model(t26_engine_t *engine)`

释放并清空用户词频表、用户二元表，清空 `last_word`，回到冷启动。不影响静态词库。`engine == NULL` 返回 `T26_ERR_INVALID_ARGUMENT`。

### `t26_error_t t26_get_stats(const t26_engine_t *engine, t26_stats_t *out)`

读取词库、形态与用户模型统计。任一指针为 NULL 返回 `T26_ERR_INVALID_ARGUMENT`；成功写满 `out` 并返回 `T26_OK`。只读。

## 9. 典型调用模式

### 9.1 一次按键循环（输入法前端）

1. 用户按键：把字母（小写）追加到当前字母串，或把空格/撇号加入分隔；调用 `t26_query(engine, letters, &options, &out)`。
2. 展示 `out.items` 的 `text`、类别徽标；若 `abbreviated` 为 1 可显示“简拼/混拼”提示；若为 COMPLETION/FUZZY 可提示补全键 `keys`。
3. 用户选第 k 个候选：取 `out.items[k].text` 调用 `t26_commit(engine, text)` 上屏；清空字母串继续。
4. `t26_candidates_free(&out)`。

### 9.2 使用上下文预测

```c
t26_commit(engine, "你好");
t26_candidates_t next = {0};
t26_predict(engine, &next);          /* next.items[0].text == "吗" */
if (next.count > 0) {
    char chosen[T26_TEXT_CAP];
    strcpy(chosen, next.items[0].text);
    t26_candidates_free(&next);
    t26_commit(engine, chosen);       /* 上屏预测词并学习“你好→吗” */
}
t26_reset_context(engine);            /* 不再参考上次上屏，保留学习 */
```

`t26_predict` 之后要 `t26_commit` 同一候选时，先把 `text` 复制到自己的缓冲区再释放 `next`，不要保留指向 `items` 的指针。

### 9.3 常用开关组合

```c
t26_query_options_t o;
t26_query_options_init(&o);
o.flags = T26_QUERY_NO_ABBREVIATION;                              /* 只要全拼（含全拼前缀补齐） */
o.flags = T26_QUERY_NO_COMPLETION;                                /* 不要补齐 */
o.flags = T26_QUERY_NO_COMPLETION | T26_QUERY_NO_FUZZY;           /* 只要完整形态 */
o.flags = T26_QUERY_FORCE_FUZZY;                                  /* 正常结果之外强制追加纠错 */
o.max_candidates = 32;
o.beam_width = 32;
```

## 10. 线程安全与生命周期

| 场景 | 是否安全 |
|---|---|
| 多线程同时对**同一实例**调用 `t26_query`/`t26_predict`/`t26_get_stats` | 安全（只读，无内部写缓存） |
| 一线程调用 `commit`/`reset_context`/`clear_user_model`，同时另一线程调用任意函数 | 不安全；需调用方加锁或分时 |
| 不同线程操作**不同实例** | 安全（无全局可变状态） |
| 多线程同时释放同一个 `t26_candidates_t` | 不安全；结果对象由调用线程独占 |
| `t26_destroy(engine)` 与任何其它使用该 `engine` 的调用并发 | 不安全 |

若需要同实例线程安全，建议在应用层为每个实例配一把互斥锁，把所有 API 调用放在锁内。`t26_create` 耗时约 100ms，可在后台线程预先创建多个实例或提前初始化。

## 11. ABI 与版本

- 公开 API 前缀 `t26_`/`T26_`；内部类型与函数以 `t26_internal.h` 为界不对外保证。
- 语义化版本：补丁版不改 ABI；次版本只追加符号/枚举值；主版本才允许破坏性 ABI 变更。
- `t26_query_options_t` 以 `struct_size` 做前向兼容检查；跨大版本升级需重新编译。
- 候选结构体使用固定缓冲，`sizeof(t26_candidate_t)` 以头文件为准（当前 1,048 字节）；不要用旧头文件解释新库返回的内存。
- 当前默认静态库；Windows 下未配置 DLL 导出宏，不承诺 `BUILD_SHARED_LIBS=ON` 的 ABI 用法。

## 12. 完整示例程序

源码见 `examples/t26_quickstart.c`，核心片段：

```c
#include "t26.h"
#include <stdio.h>

static void show(const t26_candidates_t *out) {
    for (size_t i = 0; i < out->count; ++i) {
        printf("%2zu. %-12s %-22s %-16s %s%s\n", i + 1, out->items[i].text,
               out->items[i].pinyin, out->items[i].keys,
               t26_candidate_kind_name(out->items[i].kind),
               out->items[i].abbreviated ? " (abbr)" : "");
    }
}

int main(void) {
    t26_engine_t *engine = t26_create();
    t26_candidates_t out = {0};
    t26_query_options_t options;
    if (engine == NULL) return 1;
    t26_query_options_init(&options);
    options.max_candidates = 5;

    const char *inputs[] = {"zhongguo", "zg", "zhongg", "zhonggu", "xi'an", "zhonhguo"};
    for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        printf("--- %s ---\n", inputs[i]);
        if (t26_query(engine, inputs[i], &options, &out) == T26_OK) {
            show(&out);
            t26_candidates_free(&out);
        }
    }
    t26_commit(engine, "你好");
    if (t26_query(engine, "ma", &options, &out) == T26_OK) {
        show(&out);                      /* 吗 排第一 */
        t26_candidates_free(&out);
    }
    if (t26_predict(engine, &out) == T26_OK) {
        show(&out);                      /* 下一词推荐：吗 / 世界 / 朋友 … */
        t26_candidates_free(&out);
    }
    t26_destroy(engine);
    return 0;
}
```

UCRT64 编译运行（项目根目录）：

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
gcc -std=c11 -O2 -Iinclude examples\t26_quickstart.c build\ucrt64\libt26.a -o build\ucrt64\t26_quickstart_doc.exe
.\build\ucrt64\t26_quickstart_doc.exe
```

## 13. 常见接口问题

- **忘记释放候选**：`out.items` 由 API 分配，必须 `t26_candidates_free(&out)`。
- **释放后使用**：`items[i].text` 在 `t26_candidates_free` 后失效，需要保留就复制到自己的缓冲区。
- **把 `keys` 当作用户输入**：补齐/纠错候选的 `keys` 是补全/更正后的目标键序列；展示用户输入请保留原始 `input`。
- **用 `score` 做业务判断**：它只用于排序调试；类别用 `kind`，纠错距离用 `correction_distance`，是否简拼用 `abbreviated`。
- **把 `t26_query` 的 `out` 直接复用而不释放**：会泄漏上一轮结果；要么先 free，要么每轮用新的零初始化局部变量。
- **误以为 `xi'an` 与 `xian` 等价**：撇号/空格是硬音节边界，`xi'an` 只接受在 `x` 与 `a` 之间切分的形态；需要单音节 `xian`（先）时不要加撇号。
- **对简拼结果调用纠错**：纠错只对完整全拼形态生效；简拼/混拼输入不会得到 FUZZY 候选。
