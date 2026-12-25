/**
 * @file pinyin9.h
 * @brief pinyin9 — 九宫格拼音输入引擎公开 C API（C11）。
 *
 * 典型用法：
 *   pinyin9_t *engine = pinyin9_create();
 *   pinyin9_candidates_t out = {0};
 *   pinyin9_query(engine, "9466", NULL, &out);   // 补齐候选：中、中国 ...
 *   pinyin9_commit(engine, out.items[0].text);  // 上屏并更新上下文
 *   pinyin9_candidates_free(&out);
 *   pinyin9_destroy(engine);
 *
 * 输入：只接受数字 2-9；ASCII 空白与撇号 ' 仅作分隔符被忽略。
 * 线程模型：引擎实例不共享可变状态；同一实例的写操作（commit/reset/clear）
 * 必须由调用方串行化，写操作期间不得并发 query。只读查询可由多个线程并发调用。
 */
#ifndef PINYIN9_H
#define PINYIN9_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PINYIN9_VERSION_MAJOR 1
#define PINYIN9_VERSION_MINOR 0
#define PINYIN9_VERSION_PATCH 0
#define PINYIN9_VERSION_STRING "1.0.0"

/** 输入最多允许的有效数字位数（分隔符不计）。 */
#define PY9_MAX_INPUT_DIGITS 64
/** 单次 query 最多返回的候选数。 */
#define PY9_MAX_CANDIDATES 64
/** 候选 text 缓冲区字节容量（含结尾 NUL，UTF-8）。 */
#define PY9_TEXT_CAP 256
/** 候选 pinyin 缓冲区字节容量（含结尾 NUL）。 */
#define PY9_PINYIN_CAP 512
/** 候选完整数字串缓冲区字节容量（含结尾 NUL）。 */
#define PY9_DIGITS_CAP 128

typedef struct pinyin9 pinyin9_t;

/** API 返回码。所有函数返回 0 表示成功，负数表示失败。 */
typedef enum pinyin9_error {
    PY9_OK = 0,
    /** 空指针、非法选项结构或未知标志。 */
    PY9_ERR_INVALID_ARGUMENT = -1,
    /** 输入含 2-9、空白、撇号以外的字符。 */
    PY9_ERR_INVALID_DIGIT = -2,
    /** 有效数字超过 PY9_MAX_INPUT_DIGITS 位。 */
    PY9_ERR_INPUT_TOO_LONG = -3,
    /** 内存分配失败。 */
    PY9_ERR_NO_MEMORY = -4,
    /** pinyin9_pinyin_to_digits 收到非法字符或空拼音。 */
    PY9_ERR_INVALID_PINYIN = -5,
    /** pinyin9_pinyin_to_digits 输出缓冲区不足。 */
    PY9_ERR_BUFFER_TOO_SMALL = -6,
    /** 内置词库损坏或无法建立索引（通常不应发生）。 */
    PY9_ERR_INTERNAL = -7
} pinyin9_error_t;

/** 候选来源。结果按得分降序；补齐/纠错带罚分，同类同分时按类别次序。 */
typedef enum pinyin9_candidate_kind {
    /** 数字串被完整解析（词库词、单字或组句）。 */
    PY9_CAND_EXACT = 0,
    /** 智能补齐：把输入尾部扩展为更长音节或整词后得到；digits 为补全后的数字串。 */
    PY9_CAND_COMPLETION = 1,
    /** 纠错回退：对输入做一次增/删/改后命中的候选；correction_distance 为 1。 */
    PY9_CAND_FUZZY = 2,
    /** 空输入时的下一词预测或起始推荐；digits 为该候选自身的数字串。 */
    PY9_CAND_PREDICTION = 3
} pinyin9_candidate_kind_t;

/** pinyin9_query 的可选行为标志，可按位或。 */
typedef enum pinyin9_query_flag {
    /** 关闭尾部补齐，只返回完整匹配。 */
    PY9_QUERY_NO_COMPLETION = 1u << 0,
    /** 关闭编辑距离为 1 的纠错回退。 */
    PY9_QUERY_NO_FUZZY = 1u << 1,
    /** 即使已有可用结果也追加纠错候选；纠错带罚分并参与统一得分排序。 */
    PY9_QUERY_FORCE_FUZZY = 1u << 2,
    /** 空输入时不返回预测/起始推荐。 */
    PY9_QUERY_NO_PREDICTION = 1u << 3
} pinyin9_query_flag_t;

typedef struct pinyin9_query_options {
    /** 必须为 sizeof(pinyin9_query_options_t)；传 0 也按当前版本解释。 */
    uint32_t struct_size;
    /** pinyin9_query_flag_t 的按位或。未知位会返回 PY9_ERR_INVALID_ARGUMENT。 */
    uint32_t flags;
    /** 返回候选上限；<=0 用默认值 20，超过 64 按 64 截断。 */
    int max_candidates;
    /** 组句 DP 每层保留的路径数；<=0 用默认值 24，范围 4-64。 */
    int beam_width;
    /** 精确结果少于该值且没有高置信精确结果时触发纠错；负数用默认值 6，0 表示仅无精确时。 */
    int fuzzy_min_exact;
} pinyin9_query_options_t;

/** 单个候选。数组由 pinyin9_candidates_t 拥有，调用方不要单独 free。 */
typedef struct pinyin9_candidate {
    /** 候选中文 UTF-8 文本，NUL 结尾。 */
    char text[PY9_TEXT_CAP];
    /** 无调小写拼音，音节以单个空格分隔，ü 写作 v。 */
    char pinyin[PY9_PINYIN_CAP];
    /** 候选自身的完整九宫格数字串（不是用户原始输入）。 */
    char digits[PY9_DIGITS_CAP];
    /** 候选类别。 */
    pinyin9_candidate_kind_t kind;
    /** 纠错编辑距离；非 FUZZY 候选为 0。 */
    int correction_distance;
    /** 内部排序得分，越大越靠前；仅用于调试和展示，不保证跨版本稳定。 */
    double score;
} pinyin9_candidate_t;

/** 候选数组。零初始化后传给 pinyin9_query / pinyin9_predict，使用后必须 free。 */
typedef struct pinyin9_candidates {
    pinyin9_candidate_t *items;
    size_t count;
    size_t capacity;
} pinyin9_candidates_t;

/** 词库与用户模型统计信息。 */
typedef struct pinyin9_stats {
    size_t entries;        /**< 词条总数（含同字多音与多字词）。 */
    size_t characters;     /**< 单字词条数（同字多音分别计数）。 */
    size_t words;          /**< 多字词条数。 */
    size_t trie_nodes;     /**< 数字 Trie 节点数。 */
    size_t user_words;     /**< 用户词频表中的词条数。 */
    size_t user_bigrams;   /**< 用户二元上下文表中的词对数。 */
} pinyin9_stats_t;

/** 返回语义化版本字符串，例如 "1.0.0"。 */
const char *pinyin9_version(void);

/** 返回错误码的可读英文说明；未知错误码返回 "unknown error"。 */
const char *pinyin9_strerror(pinyin9_error_t error);

/** 返回候选类别的英文名称（exact/completion/fuzzy/prediction/unknown）。 */
const char *pinyin9_candidate_kind_name(pinyin9_candidate_kind_t kind);

/** 字母到九宫格数字（2-9）；支持 A-Z/a-z，u/v 都映射到 8，非法字母返回 -1。 */
int pinyin9_letter_to_digit(char letter);

/**
 * 把无调拼音转为数字串。只接受 ASCII 字母、空白（空格/制表/换行/回车）和撇号；大小写不敏感。
 * 例："zhong guo" -> "94664486"，"lv" -> "58"。
 * @param out_size 是 out 的字节容量，至少为结果长度 + 1。
 * 成功返回 PY9_OK；空拼音返回 PY9_ERR_INVALID_PINYIN。
 */
pinyin9_error_t pinyin9_pinyin_to_digits(const char *pinyin, char *out, size_t out_size);

/** 创建引擎并装载内置词库、建立数字 Trie。失败返回 NULL（内存不足时）。 */
pinyin9_t *pinyin9_create(void);

/** 销毁引擎；传入 NULL 安全。 */
void pinyin9_destroy(pinyin9_t *engine);

/** 填充默认查询选项（max_candidates=20, beam_width=24, fuzzy_min_exact=6）。 */
void pinyin9_query_options_init(pinyin9_query_options_t *options);

/**
 * 查询候选。
 * - input 为 NULL 或 out 为 NULL 返回 PY9_ERR_INVALID_ARGUMENT；失败时 out 被清零。
 * - 空输入：返回上下文预测/起始推荐（受 NO_PREDICTION 影响）。
 * - 非空输入：精确/补齐候选；无高置信精确结果且精确数不足时回退到编辑距离 1 的纠错。
 * - 成功时 out 由函数分配，调用方必须用 pinyin9_candidates_free 释放。
 * - 不修改引擎状态；同一引擎的并发只读 query 安全。
 */
pinyin9_error_t pinyin9_query(const pinyin9_t *engine, const char *input,
                              const pinyin9_query_options_t *options,
                              pinyin9_candidates_t *out);

/** 等价于用默认选项查询空输入，返回下一词预测/起始推荐。 */
pinyin9_error_t pinyin9_predict(const pinyin9_t *engine, pinyin9_candidates_t *out);

/** 释放候选数组并清零；传入 NULL 或已释放的结构安全。 */
void pinyin9_candidates_free(pinyin9_candidates_t *candidates);

/**
 * 上屏一个候选或任意非空文本（调用方应传 UTF-8；实现只检查 1..255 字节长度）。
 * 更新用户词频、{上次上屏 -> 本次} 二元计数和当前上下文。重复调用会增强该词排序。
 */
pinyin9_error_t pinyin9_commit(pinyin9_t *engine, const char *text);

/** 清除当前上下文（下一词预测不再参考上次上屏），保留已学习词频。 */
pinyin9_error_t pinyin9_reset_context(pinyin9_t *engine);

/** 清空用户词频、二元上下文与当前上下文，回到初始冷启动状态。 */
pinyin9_error_t pinyin9_clear_user_model(pinyin9_t *engine);

/** 读取词库与用户模型统计；engine 或 out 为 NULL 返回 PY9_ERR_INVALID_ARGUMENT。 */
pinyin9_error_t pinyin9_get_stats(const pinyin9_t *engine, pinyin9_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* PINYIN9_H */
