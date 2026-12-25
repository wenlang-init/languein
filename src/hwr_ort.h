/* hwr_ort.h — internal ONNX Runtime backend interface (not a public header). */
#ifndef HWR_ORT_H
#define HWR_ORT_H

#include "hwr.h"

#include <stddef.h>
#include <stdint.h>

typedef struct HwrBackend HwrBackend;

/* Candidate filter used for HWR_QUERY_EXACT_STROKES_ONLY. Return non-zero to accept. */
typedef int (*HwrBackendFilter)(void *user, uint32_t codepoint);

/*
 * Create the PP-OCRv6 backend.
 * model_path / dict_path / runtime_path are UTF-8 paths; NULL selects the built-in search.
 * threads: 0 = ONNX Runtime default, >0 = intra-op thread count.
 * On failure *out is NULL and HWR_ERR_BACKEND (runtime unavailable) or HWR_ERR_MODEL
 * (model/dictionary missing or invalid) is returned.
 */
hwr_error_t hwr_backend_create(const char *model_path, const char *dict_path,
                               const char *runtime_path, int threads, HwrBackend **out);
void hwr_backend_destroy(HwrBackend *backend);

/*
 * Recognize 1..HWR_MAX_STROKES strokes. Writes up to max_candidates entries into items
 * (capacity >= max_candidates), each with text/codepoint/score/distance filled and template
 * fields zeroed. Only CJK ideograph classes are emitted; filter may further restrict them.
 * On success *out_count is set (possibly 0).
 */
hwr_error_t hwr_backend_recognize(HwrBackend *backend, const hwr_stroke_t *strokes, size_t stroke_count,
                                  size_t max_candidates, HwrBackendFilter filter, void *filter_user,
                                  hwr_candidate_t *items, size_t *out_count);

#endif /* HWR_ORT_H */
