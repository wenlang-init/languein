/**
 * @file hwr.h
 * @brief hwr 2.0 — 离线手写单字识别引擎公开 C API（C11）。
 *
 * 输入：1..24 笔手写轨迹（每笔 1..512 个点，float 坐标，单位任意）。
 * 输出：按模型置信度降序排列的候选汉字（默认 10 个，最多 32 个）。
 *
 * 识别后端：开源 PP-OCRv6 small 手写识别模型（PaddleOCR，Apache-2.0），
 * 由 ONNX Runtime（MIT）在本地推理。引擎把笔画渲染成灰度图（与笔顺无关），
 * 不做自研识别算法；不依赖网络。
 *
 * 运行依赖：onnxruntime.dll（随项目 third_party/onnxruntime 提供）以及模型文件
 * ppocrv6_small_rec.onnx / dict_v6.txt（随项目 models/ppocrv6 提供）。
 * hwr_create() 会按约定目录自动查找，详见 docs/hwr/API.md。
 *
 * 线程模型：引擎创建后只读；同一实例的 hwr_recognize 可被多个线程并发调用
 * （底层 ONNX Runtime 会话支持并发 Run）。
 */
#ifndef HWR_H
#define HWR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HWR_VERSION_MAJOR 2
#define HWR_VERSION_MINOR 0
#define HWR_VERSION_PATCH 0
#define HWR_VERSION_STRING "2.0.0"

/** 模板查询 API 返回的每笔采样点数（模板仍来自 hanzi-writer-data，仅用于示例/校验）。 */
#define HWR_RESAMPLE_POINTS 16
/** 一次识别允许的最大笔画数。 */
#define HWR_MAX_STROKES 24
/** 单个输入笔画允许的最大采样点数。 */
#define HWR_MAX_STROKE_POINTS 512
/** 单次识别最多返回的候选数。 */
#define HWR_MAX_CANDIDATES 32
/** 默认返回候选数。 */
#define HWR_DEFAULT_MAX_CANDIDATES 10
/** 候选 text 缓冲区字节容量（UTF-8 单字 + NUL）。 */
#define HWR_TEXT_CAP 8

typedef struct hwr_engine hwr_engine_t;

/** 手写轨迹上的一个采样点；x 向右、y 向下为正，单位任意。 */
typedef struct hwr_point {
    float x;
    float y;
} hwr_point_t;

/** 一笔手写轨迹：points 指向 point_count 个点，按书写先后排列。 */
typedef struct hwr_stroke {
    const hwr_point_t *points;
    size_t point_count;
} hwr_stroke_t;

/** API 返回码：0 成功，负数为失败。 */
typedef enum hwr_error {
    HWR_OK = 0,
    /** 空指针、非法选项结构或未知标志。 */
    HWR_ERR_INVALID_ARGUMENT = -1,
    /** stroke_count 为 0（没有可识别的笔迹）。 */
    HWR_ERR_NO_STROKES = -2,
    /** stroke_count 超过 HWR_MAX_STROKES。 */
    HWR_ERR_TOO_MANY_STROKES = -3,
    /** 某笔 points 为 NULL、point_count 为 0 或超过上限，或坐标含 NaN/Inf。 */
    HWR_ERR_INVALID_STROKE = -4,
    /** 内存分配失败。 */
    HWR_ERR_NO_MEMORY = -5,
    /** 输出缓冲区不足（模板查询时 *out_stroke_count 返回所需笔数）。 */
    HWR_ERR_BUFFER_TOO_SMALL = -6,
    /** 模板库中没有该字符（或索引越界）。 */
    HWR_ERR_NOT_FOUND = -7,
    /** 内部错误（例如后端尚未就绪）。 */
    HWR_ERR_INTERNAL = -8,
    /** ONNX Runtime 动态库无法加载或 API 版本不兼容。 */
    HWR_ERR_BACKEND = -9,
    /** PP-OCRv6 模型/字典缺失、格式不符，或 ONNX Runtime 推理失败。 */
    HWR_ERR_MODEL = -10
} hwr_error_t;

/** hwr_recognize 的可选标志，可按位或。 */
typedef enum hwr_query_flag {
    /** 只返回“模板笔画数 == 输入笔画数”的候选（仅对模板库中的 3500 字生效）；默认不限制笔画数。 */
    HWR_QUERY_EXACT_STROKES_ONLY = 1u << 0
} hwr_query_flag_t;

typedef struct hwr_options {
    /** 必须为 sizeof(hwr_options_t)；传 0 也按当前版本解释。 */
    uint32_t struct_size;
    /** hwr_query_flag_t 的按位或；未知位返回 HWR_ERR_INVALID_ARGUMENT。 */
    uint32_t flags;
    /** 返回候选上限；<=0 用默认值 10，超过 32 按 32 截断。 */
    int max_candidates;
} hwr_options_t;

/** 引擎创建配置（hwr_create_ex 使用）。 */
typedef struct hwr_config {
    /** 必须为 sizeof(hwr_config_t)；传 0 也按当前版本解释。 */
    uint32_t struct_size;
    /** PP-OCRv6 识别模型 ONNX 文件路径（UTF-8）；NULL = 自动查找。 */
    const char *model_path;
    /** 模型配套字典文件路径（UTF-8）；NULL = 自动查找（若指定了 model_path 则取同目录 dict_v6.txt）。 */
    const char *dict_path;
    /** onnxruntime.dll 路径（UTF-8）；NULL = 自动查找（环境变量 HWR_ORT_DLL、exe 同目录、标准搜索）。 */
    const char *runtime_path;
    /** ONNX Runtime 会话 intra-op 线程数；0 = 由运行时决定，负数非法。 */
    int intra_op_threads;
} hwr_config_t;

/** 单个候选。数组由 hwr_candidates_t 拥有，调用方不要单独 free。 */
typedef struct hwr_candidate {
    /** 候选汉字 UTF-8，NUL 结尾。 */
    char text[HWR_TEXT_CAP];
    /** 候选的 Unicode 码点。 */
    uint32_t codepoint;
    /** 该字在随附 3500 字笔顺模板库中的笔画数；不在其中时为 0。 */
    uint32_t stroke_count;
    /** 本次识别的输入笔画数。 */
    uint32_t matched_strokes;
    /** 1 = stroke_count != 0 且与输入笔画数相等（仅作信息提示，不参与模型排序）；否则为 0。 */
    int complete;
    /** 1.0 - score，越小置信度越高。 */
    double distance;
    /** 模型置信度（各时间步 softmax 对该类的最大值），0..1，越大越可信；不是校准过的概率。 */
    double score;
} hwr_candidate_t;

/** 候选数组。零初始化后传给 hwr_recognize，使用后必须 hwr_candidates_free。 */
typedef struct hwr_candidates {
    hwr_candidate_t *items;
    size_t count;
    size_t capacity;
} hwr_candidates_t;

/** 模板库统计（模板仅用于示例笔迹与笔画数提示，不参与识别排序）。 */
typedef struct hwr_stats {
    size_t templates;      /**< 模板字符数（3500）。 */
    size_t total_strokes;  /**< 所有模板的笔画总数。 */
    size_t min_strokes;    /**< 模板最少笔画数（1）。 */
    size_t max_strokes;    /**< 模板最多笔画数（24）。 */
} hwr_stats_t;

/** 返回语义化版本字符串，例如 "2.0.0"。 */
const char *hwr_version(void);
/** 返回错误码的可读英文说明；未知错误码返回 "unknown error"。 */
const char *hwr_strerror(hwr_error_t error);

/**
 * 创建识别引擎：自动查找 onnxruntime.dll、PP-OCRv6 模型与字典并初始化 ONNX Runtime 会话。
 * 失败返回 NULL（内存不足、运行库/模型缺失等）；需要具体错误码与自定义路径请用 hwr_create_ex。
 */
hwr_engine_t *hwr_create(void);
/** 填充默认配置：struct_size=sizeof，路径均为 NULL（自动查找），intra_op_threads=0。 */
void hwr_config_init(hwr_config_t *config);
/**
 * 按配置创建引擎。config 为 NULL 等价于默认配置。
 * 成功返回 HWR_OK 并设置 *out_engine；失败返回 HWR_ERR_INVALID_ARGUMENT /
 * HWR_ERR_BACKEND / HWR_ERR_MODEL / HWR_ERR_NO_MEMORY，*out_engine 为 NULL。
 * 模型与字典是运行时外部文件（默认位于 exe 同目录 models\ppocrv6\，或环境变量
 * HWR_PPOCR_MODEL / HWR_PPOCR_DICT 指定的位置），详见 docs/hwr/API.md。
 */
hwr_error_t hwr_create_ex(const hwr_config_t *config, hwr_engine_t **out_engine);
/** 销毁引擎；传入 NULL 安全。 */
void hwr_destroy(hwr_engine_t *engine);
/** 填充默认选项：max_candidates=10，flags=0。 */
void hwr_options_init(hwr_options_t *options);

/**
 * 识别手写笔画并返回候选。
 * - engine / strokes / out 为 NULL → HWR_ERR_INVALID_ARGUMENT；失败时 out 被清零。
 * - strokes[0..stroke_count-1] 按书写顺序给出，每笔至少 1 个点。
 * - 引擎把全部笔画渲染为归一化灰度图交给 PP-OCRv6 模型，不要求标准笔顺，也不要求笔画数等于模板。
 * - 返回顺序：按模型置信度 score 降序（同分按字典顺序）；仅返回汉字（CJK 统一表意文字）。
 * - 成功时 out 由函数分配，调用方必须用 hwr_candidates_free 释放；无汉字候选时 out.count == 0。
 * - 不修改引擎状态；同一实例可并发调用。
 */
hwr_error_t hwr_recognize(const hwr_engine_t *engine, const hwr_stroke_t *strokes,
                          size_t stroke_count, const hwr_options_t *options,
                          hwr_candidates_t *out);
/** 释放候选数组并清零；传入 NULL 或已释放的结构安全。 */
void hwr_candidates_free(hwr_candidates_t *candidates);
/** 读取模板库统计；engine 或 out 为 NULL 返回 HWR_ERR_INVALID_ARGUMENT。 */
hwr_error_t hwr_get_stats(const hwr_engine_t *engine, hwr_stats_t *out);
/** 返回模板字符数（engine 为 NULL 时返回 0）。 */
size_t hwr_template_count(const hwr_engine_t *engine);
/** 返回第 index 个模板的 UTF-8 文本；越界或 engine 为 NULL 返回 NULL。顺序按笔画数、码点排序。 */
const char *hwr_template_text(const hwr_engine_t *engine, size_t index);
/**
 * 读取某个字符的模板笔画（每笔固定 HWR_RESAMPLE_POINTS 个点，坐标已归一化到 [0,1]）。
 * out_points 依次存放各笔的点；*out_stroke_count 返回该字符的笔画数。
 * 若 out_points 为 NULL 或 max_points < 所需点数，返回 HWR_ERR_BUFFER_TOO_SMALL 并仍设置 *out_stroke_count。
 * 字符不在模板库中返回 HWR_ERR_NOT_FOUND。用于示例、GUI“示例笔迹”与测试。
 */
hwr_error_t hwr_template_strokes(const hwr_engine_t *engine, const char *text,
                                 hwr_point_t *out_points, size_t max_points,
                                 size_t *out_stroke_count);

#ifdef __cplusplus
}
#endif

#endif /* HWR_H */
