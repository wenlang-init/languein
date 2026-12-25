#include "hwr.h"

#include <stddef.h>

const char *hwr_version(void) { return HWR_VERSION_STRING; }

const char *hwr_strerror(hwr_error_t error) {
    switch (error) {
    case HWR_OK: return "ok";
    case HWR_ERR_INVALID_ARGUMENT: return "invalid argument";
    case HWR_ERR_NO_STROKES: return "no strokes to recognize";
    case HWR_ERR_TOO_MANY_STROKES: return "too many strokes (maximum 24)";
    case HWR_ERR_INVALID_STROKE: return "invalid stroke (empty, too many points, or non-finite coordinate)";
    case HWR_ERR_NO_MEMORY: return "out of memory";
    case HWR_ERR_BUFFER_TOO_SMALL: return "output buffer is too small";
    case HWR_ERR_NOT_FOUND: return "character not found in template library";
    case HWR_ERR_INTERNAL: return "internal error";
    case HWR_ERR_BACKEND: return "ONNX Runtime backend unavailable (onnxruntime.dll missing or incompatible)";
    case HWR_ERR_MODEL: return "PP-OCRv6 model or dictionary missing, invalid, or inference failed";
    default: return "unknown error";
    }
}

void hwr_config_init(hwr_config_t *config) {
    if (config == NULL) return;
    config->struct_size = (uint32_t)sizeof(*config);
    config->model_path = NULL;
    config->dict_path = NULL;
    config->runtime_path = NULL;
    config->intra_op_threads = 0;
}

void hwr_options_init(hwr_options_t *options) {
    if (options == NULL) return;
    options->struct_size = (uint32_t)sizeof(*options);
    options->flags = 0u;
    options->max_candidates = HWR_DEFAULT_MAX_CANDIDATES;
}
