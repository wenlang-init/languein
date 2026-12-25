#include "tts.h"

#include <stddef.h>

const char *tts_version(void) { return TTS_VERSION_STRING; }

const char *tts_strerror(tts_error_t error) {
    switch (error) {
    case TTS_OK: return "ok";
    case TTS_ERR_INVALID_ARGUMENT: return "invalid argument";
    case TTS_ERR_NO_MEMORY: return "out of memory";
    case TTS_ERR_NOT_AVAILABLE: return "Windows SAPI speech synthesis is not available";
    case TTS_ERR_SYNTHESIS: return "SAPI speech synthesis failed";
    case TTS_ERR_VOICE_NOT_FOUND: return "requested voice was not found";
    case TTS_ERR_IO: return "cannot create or finish the output WAV file";
    default: return "unknown error";
    }
}

void tts_config_init(tts_config_t *config) {
    if (config == NULL) return;
    config->struct_size = (uint32_t)sizeof(*config);
    config->voice_name = NULL;
    config->rate = 0;
    config->volume = 100;
}
