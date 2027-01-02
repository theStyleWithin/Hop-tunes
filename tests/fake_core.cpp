// SPDX-License-Identifier: LicenseRef-REE-2.0
// A tiny libretro core for the tests: a 64x48 picture whose colour is the frame number plus the buttons held, a short tone, and a state of one counter.
#include "libretro.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace {
enum { Normal, Crash, Hang, HardwareOnly } mode = Normal;
retro_environment_t env;
retro_video_refresh_t video;
retro_audio_sample_batch_t audioBatch;
retro_input_poll_t poll;
retro_input_state_t input;
uint32_t frames = 0;
uint8_t saveRam[16];
std::vector<uint32_t> picture(64 * 48);
}

extern "C" {
RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }
RETRO_API void retro_set_environment(retro_environment_t e) { env = e; }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t v) { video = v; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) {}
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t a) { audioBatch = a; }
RETRO_API void retro_set_input_poll(retro_input_poll_t p) { poll = p; }
RETRO_API void retro_set_input_state(retro_input_state_t i) { input = i; }
RETRO_API void retro_init(void) { frames = 0; std::memset(saveRam, 0, sizeof saveRam); }
RETRO_API void retro_deinit(void) {}
RETRO_API void retro_get_system_info(retro_system_info *i)
{
    std::memset(i, 0, sizeof *i);
    i->library_name = "Fake core";
    i->library_version = "1.0";
    i->valid_extensions = "fake|FAKE2";
    i->need_fullpath = false;
}
RETRO_API void retro_get_system_av_info(retro_system_av_info *i)
{
    std::memset(i, 0, sizeof *i);
    i->geometry.base_width = i->geometry.max_width = 64;
    i->geometry.base_height = i->geometry.max_height = 48;
    i->timing.fps = 50.0;
    i->timing.sample_rate = 32000.0;
}
RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}
RETRO_API void retro_reset(void) { frames = 0; }
RETRO_API bool retro_load_game(const retro_game_info *g)
{
    int fmt = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt)) return false;
    if (!g || !g->data || g->size < 4 || std::memcmp(g->data, "FAKE", 4) != 0) return false;   // the "game" must start with FAKE
    mode = Normal;
    if (g->size >= 9 && std::memcmp(static_cast<const char *>(g->data) + 4, "CRASH", 5) == 0) mode = Crash;       // FAKECRASH...: dies on its third frame
    if (g->size >= 8 && std::memcmp(static_cast<const char *>(g->data) + 4, "HANG", 4) == 0) mode = Hang;         // FAKEHANG...: gets stuck inside a frame
    return true;
}
RETRO_API void retro_unload_game(void) {}
RETRO_API void retro_run(void)
{
    poll();
    ++frames;
    if (mode == Crash && frames >= 3) { volatile int *p = nullptr; *p = 1; }
    if (mode == Hang && frames >= 3) { for (;;) {} }
    unsigned held = 0;
    for (unsigned i = 0; i < 16; ++i) if (input(0, RETRO_DEVICE_JOYPAD, 0, i)) held |= 1u << i;
    for (auto &px : picture) px = 0xFF000000u | (held << 8) | (frames & 0xFF);
    video(picture.data(), 64, 48, 64 * 4);
    int16_t tone[640 * 2];
    for (int i = 0; i < 640; ++i) tone[2 * i] = tone[2 * i + 1] = int16_t((i % 40) * 100);
    audioBatch(tone, 640);                           // 640 frames at 32 kHz = one 50 Hz frame
}
RETRO_API size_t retro_serialize_size(void) { return sizeof frames; }
RETRO_API bool retro_serialize(void *d, size_t n) { if (n < sizeof frames) return false; std::memcpy(d, &frames, sizeof frames); return true; }
RETRO_API bool retro_unserialize(const void *d, size_t n) { if (n < sizeof frames) return false; std::memcpy(&frames, d, sizeof frames); return true; }
RETRO_API void *retro_get_memory_data(unsigned id) { return id == RETRO_MEMORY_SAVE_RAM ? saveRam : nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned id) { return id == RETRO_MEMORY_SAVE_RAM ? sizeof saveRam : 0; }
}
