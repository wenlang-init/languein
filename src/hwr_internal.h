#ifndef HWR_INTERNAL_H
#define HWR_INTERNAL_H

#include "hwr.h"
#include "hwr_ort.h"

#include <stddef.h>
#include <stdint.h>

/* 由 tools/build_hwr_templates.py 生成的模板记录（见 hwr_templates.inc）。
 * 模板只用于示例笔迹、模板查询以及候选的笔画数提示；识别由 PP-OCRv6 后端完成。 */
typedef struct HwrTemplateRecord {
    const char *text;      /* UTF-8 单字，NUL 结尾 */
    uint32_t offset;       /* 在 HWR_TEMPLATE_POINTS 中的字节偏移 */
    uint16_t stroke_count; /* 笔画数 1..24 */
} HwrTemplateRecord;

struct hwr_engine {
    size_t template_count;
    size_t total_strokes;
    size_t min_strokes;
    size_t max_strokes;
    HwrBackend *backend;   /* PP-OCRv6 + ONNX Runtime 后端 */
};

#endif /* HWR_INTERNAL_H */
