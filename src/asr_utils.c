#include "asr.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

const char *asr_version(void) { return ASR_VERSION_STRING; }

const char *asr_strerror(asr_error_t error) {
    switch (error) {
    case ASR_OK: return "ok";
    case ASR_ERR_INVALID_ARGUMENT: return "invalid argument";
    case ASR_ERR_NO_AUDIO: return "no audio or audio too short (need at least 0.1 s at 16 kHz)";
    case ASR_ERR_INVALID_AUDIO: return "invalid audio data or unsupported WAV format";
    case ASR_ERR_NO_MEMORY: return "out of memory";
    case ASR_ERR_MODEL: return "whisper.cpp model missing, unsupported, or failed to load";
    case ASR_ERR_TRANSCRIBE: return "whisper.cpp transcription failed";
    case ASR_ERR_IO: return "file or audio device I/O error";
    default: return "unknown error";
    }
}

void asr_config_init(asr_config_t *config) {
    if (config == NULL) return;
    config->struct_size = (uint32_t)sizeof(*config);
    config->model_path = NULL;
    config->threads = 0;
}

void asr_options_init(asr_options_t *options) {
    if (options == NULL) return;
    options->struct_size = (uint32_t)sizeof(*options);
    options->language = NULL;
    options->initial_prompt = NULL;
    options->beam_size = 0;
    options->translate = 0;
    options->multi_segment = 0;
}

void asr_result_free(asr_result_t *result) {
    if (result == NULL) return;
    free(result->text);
    memset(result, 0, sizeof(*result));
    result->language_id = -1;
}

void asr_wav_free(asr_wav_t *wav) {
    if (wav == NULL) return;
    free(wav->samples);
    memset(wav, 0, sizeof(*wav));
}
