/**
 * @file t26.h
 * @brief t26 — 26 键全键盘（QWERTY）拼音输入引擎公开 C API（C11）。
 *
 * 输入：ASCII 字母 a-z（大小写不敏感，ü 写作 v）；ASCII 空白与撇号 ' 作为音节/词边界提示，
 * 允许的输入形态：全拼、纯简拼（每个音节取首字母）、全拼/简拼混拼。例如：
 *   zhongguo / zhongg / zguo / zg  -> 中国
 *   nihao / niha / nih / nh        -> 你好
 *
 * 线程模型：每个 t26_engine_t 实例独立；同一实例的写操作（commit/reset/clear）
 * 必须由调用方串行化，写操作期间不得并发 query。只读查询可并发调用。
 */
#ifndef T26_H
#define T26_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define T26_VERSION_MAJOR 1
#define T26_VERSION_MINOR 0
#define T26_VERSION_PATCH 0
#define T26_VERSION_STRING "1.0.0"

/** 输入最多允许的字母数（空白/撇号不计）。 */
#define T26_MAX_INPUT_LETTERS 64
/** 单次 query 最多返回的候选数。 */
#define T26_MAX_CANDIDATES 64
/** 候选 text 缓冲区字节容量（含 NUL，UTF-8）。 */
#define T26_TEXT_CAP 256
/** 候选 pinyin 缓冲区字节容量（含 NUL）。 */
#define T26_PINYIN_CAP 512
/** 候选 keys 缓冲区字节容量（含 NUL）：本次匹配/补齐使用的 T26 键序列。 */
#define T26_KEYS_CAP 128
/** 候选 initials 缓冲区字节容量（含 NUL）：完整拼音的逐音节首字母。 */
#define T26_INITIALS_CAP 128

typedef struct t26_engine t26_engine_t;

typedef enum t26_error {
    T26_OK = 0,
    /** 空指针、非法选项结构或未知标志。 */
    T26_ERR_INVALID_ARGUMENT = -1,
    /** 输入含 a-z、ASCII 空白、撇号以外的字符（数字、下划线、非 ASCII 字母等）。 */
    T26_ERR_INVALID_LETTER = -2,
    /** 有效字母超过 T26_MAX_INPUT_LETTERS 位。 */
    T26_ERR_INPUT_TOO_LONG = -3,
    /** 内存分配失败。 */
    T26_ERR_NO_MEMORY = -4,
    /** 内置词库/形态索引异常（通常只在数据损坏时出现）。 */
    T26_ERR_INTERNAL = -5
} t26_error_t;

typedef enum t26_candidate_kind {
    /** 输入完整覆盖一个全拼/简拼/混拼形态（或由多个形态拼成整句）。 */
    T26_CAND_EXACT = 0,
    /** 智能补齐：输入是某个形态的严格前缀，引擎补全剩余字母；keys 为补全后的键序列。 */
    T26_CAND_COMPLETION = 1,
    /** 纠错回退：输入做一次增/删/改后命中；keys 为更正后的键序列。 */
    T26_CAND_FUZZY = 2,
    /** 空输入时的下一词预测或起始推荐；keys 为预测词的完整全拼码。 */
    T26_CAND_PREDICTION = 3
} t26_candidate_kind_t;

typedef enum t26_query_flag {
    /** 关闭尾部补齐，只返回完整形态匹配（及符合条件的纠错）。 */
    T26_QUERY_NO_COMPLETION = 1u << 0,
    /** 关闭简拼/混拼形态，只允许完整全拼。 */
    T26_QUERY_NO_ABBREVIATION = 1u << 1,
    /** 关闭编辑距离 1 的纠错回退。 */
    T26_QUERY_NO_FUZZY = 1u << 2,
    /** 即使已有可用结果也追加纠错候选；纠错带罚分并参与统一得分排序。 */
    T26_QUERY_FORCE_FUZZY = 1u << 3,
    /** 空输入时不返回预测/起始推荐。 */
    T26_QUERY_NO_PREDICTION = 1u << 4
} t26_query_flag_t;

typedef struct t26_query_options {
    /** 必须为 sizeof(t26_query_options_t)；传 0 也按当前版本解释。 */
    uint32_t struct_size;
    /** t26_query_flag_t 的按位或；未知位返回 T26_ERR_INVALID_ARGUMENT。 */
    uint32_t flags;
    /** 返回候选上限；<=0 用默认值 20，超过 64 按 64 截断。 */
    int max_candidates;
    /** 组句 DP 每层保留的路径数；<=0 用默认值 24，范围 4-64。 */
    int beam_width;
    /** 精确结果少于该值且没有高置信精确结果时触发纠错；负数用默认值 6，0 表示仅无精确时。 */
    int fuzzy_min_exact;
} t26_query_options_t;

typedef struct t26_candidate {
    /** 候选中文 UTF-8 文本，NUL 结尾。 */
    char text[T26_TEXT_CAP];
    /** 完整无调拼音，音节以单个空格分隔；ü 写作 v。 */
    char pinyin[T26_PINYIN_CAP];
    /** 产生该候选使用的完整 T26 键序列（全拼/简拼/混拼，补齐时已补全）；不是用户原始输入。 */
    char keys[T26_KEYS_CAP];
    /** 完整拼音的逐音节首字母（例如“中国”为 "zg"）。 */
    char initials[T26_INITIALS_CAP];
    /** 候选类别。 */
    t26_candidate_kind_t kind;
    /** 纠错编辑距离；非 FUZZY 候选为 0。 */
    int correction_distance;
    /** 是否使用了简拼/混拼（键序列中至少一个音节只输入首字母）；1 是，0 否。 */
    int abbreviated;
    /** 内部排序得分，越大越靠前；仅用于调试/展示，不保证跨版本稳定。 */
    double score;
} t26_candidate_t;

/** 候选数组。零初始化后传给 t26_query / t26_predict，使用后必须 free。 */
typedef struct t26_candidates {
    t26_candidate_t *items;
    size_t count;
    size_t capacity;
} t26_candidates_t;

/** 词库、形态索引与用户模型统计。 */
typedef struct t26_stats {
    size_t entries;        /**< 词条总数（含同字多音与多字词）。 */
    size_t characters;     /**< 单字词条数。 */
    size_t words;          /**< 多字词条数。 */
    size_t forms;          /**< 全拼/简拼/混拼形态总数。 */
    size_t trie_nodes;     /**< 形态 Trie 节点数。 */
    size_t user_words;     /**< 用户词频表条数。 */
    size_t user_bigrams;   /**< 用户二元上下文表条数。 */
} t26_stats_t;

const char *t26_version(void);
const char *t26_strerror(t26_error_t error);
const char *t26_candidate_kind_name(t26_candidate_kind_t kind);

/** 创建引擎并装载词库、生成全拼/简拼/混拼形态与 Trie；失败返回 NULL。 */
t26_engine_t *t26_create(void);
/** 销毁引擎；传入 NULL 安全。 */
void t26_destroy(t26_engine_t *engine);
/** 填充默认查询选项（max_candidates=20, beam_width=24, fuzzy_min_exact=6）。 */
void t26_query_options_init(t26_query_options_t *options);

/**
 * 查询候选。
 * - input 为 NULL、out 为 NULL 返回 T26_ERR_INVALID_ARGUMENT；失败时 out 被清零。
 * - input 只接受 a-z（大小写不敏感）、ASCII 空白与撇号；撇号/空白表示用户要求的音节边界提示。
 * - 空输入：返回上下文预测/起始推荐（受 NO_PREDICTION 影响）。
 * - 非空：全拼/简拼/混拼精确匹配 + 前缀补齐；无高置信精确结果且精确数不足时回退到编辑距离 1 纠错。
 * - 成功时 out 由函数分配，调用方必须用 t26_candidates_free 释放。
 * - 不修改引擎状态；同一引擎的并发只读 query 安全。
 */
t26_error_t t26_query(const t26_engine_t *engine, const char *input,
                      const t26_query_options_t *options, t26_candidates_t *out);
/** 等价于用默认选项查询空输入，返回下一词预测/起始推荐。 */
t26_error_t t26_predict(const t26_engine_t *engine, t26_candidates_t *out);
void t26_candidates_free(t26_candidates_t *candidates);
/**
 * 上屏一个候选或任意非空文本（调用方应传 UTF-8；实现只检查 1..255 字节长度）。
 * 更新用户词频、{上次上屏 -> 本次} 二元计数与当前上下文；重复调用会增强排序。
 */
t26_error_t t26_commit(t26_engine_t *engine, const char *text);
/** 清除当前上下文（保留用户词频/二元表）。 */
t26_error_t t26_reset_context(t26_engine_t *engine);
/** 清空用户词频、二元表与当前上下文，恢复冷启动。 */
t26_error_t t26_clear_user_model(t26_engine_t *engine);
/** 读取词库与用户模型统计。 */
t26_error_t t26_get_stats(const t26_engine_t *engine, t26_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* T26_H */
