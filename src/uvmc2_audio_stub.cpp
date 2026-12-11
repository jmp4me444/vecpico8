// uvmc2_audio_stub.cpp — lightweight no-op Audio stub for initial UVMC2 bring-up
#include <cstring>
#include "Audio.h"

Audio::Audio(PicoRam *memory) : _memory(memory), _paused(false) {
    resetAudioState();
}

void Audio::resetAudioState() {}

audioState_t *Audio::getAudioState() { return nullptr; }
int Audio::api_sfx(int, int, int, int) { return -1; }
void Audio::api_music(int, int16_t, int16_t) {}
int16_t Audio::getCurrentSfxId(int) { return -1; }
int Audio::getCurrentNoteNumber(int) { return -1; }
int16_t Audio::getCurrentMusic() { return -1; }
int16_t Audio::getMusicPatternCount() { return 0; }
int16_t Audio::getMusicTickCount() { return 0; }
void Audio::FillAudioBuffer(void *buf, size_t, size_t size) {
    if (buf && size) std::memset(buf, 0, size);
}
void Audio::FillMonoAudioBuffer(void *buf, size_t, size_t size) {
    if (buf && size) std::memset(buf, 0, size);
}
void Audio::setPaused(bool paused) { _paused = paused; }
