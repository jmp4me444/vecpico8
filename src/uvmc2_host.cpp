// uvmc2_host.cpp — fake-08 Host implementation for Vectrex UVMC2 (RP2350)
#include <cstring>
#include <string>
#include <vector>

#include "host.h"
#include "hostVmShared.h"
#include "filehelpers.h"

extern "C" {
#include "vpy.h"
#include "uvm2_sd.h"
}

// Global vectorizer mode controlled by main.cpp (Button 2 cycles live):
//   0 = ignore color 0 (black)
//   1 = ignore dark bg (colors 0, 1, 2)
//   2 = per-color boundaries (all non-bg color transitions)
int g_vecpico8_bg_mode = 0;

// Shared input snapshot updated each frame by main.cpp
uint8_t g_vecpico8_kdown = 0;
uint8_t g_vecpico8_kheld = 0;

static inline uint8_t fb_get_pixel(const uint8_t *picoFb, int x, int y) {
    uint8_t byte = picoFb[(y * 64) + (x >> 1)];
    return (x & 1) ? ((byte >> 4) & 0x0F) : (byte & 0x0F);
}

static inline bool is_bg_color(uint8_t c, int mode) {
    if (c == 0) return true;
    if (mode == 1) return (c == 1 || c == 2);
    return false;
}

// Map PICO-8 (0..128, 0..128) to Vectrex VPy coordinates (-112..+112, +112..-112)
static inline int p8_to_vx(int x) { return ((x * 224) >> 7) - 112; }
static inline int p8_to_vy(int y) { return 112 - ((y * 224) >> 7); }

// Fast RP2350 Edge-Contour + Collinear-Merge vectorizer for 128x128 4bpp PICO-8 framebuffer
int vecpico8_render_fb_to_vectrex(const uint8_t *picoFb) {
    if (!picoFb) return 0;

    const int mode = g_vecpico8_bg_mode;
    const bool per_color = (mode == 2);
    const int min_len = 2;       // drop 1-pixel noise to preserve Vectrex beam budget
    const int max_segs = 220;    // stay comfortably inside UVM2_CMD_CAPACITY=3072
    const int bright = 100;
    int segs = 0;

    // 1. Horizontal edges (between row y-1 and row y)
    for (int y = 0; y <= 128 && segs < max_segs; y++) {
        int run_start = -1;
        for (int x = 0; x < 128; x++) {
            uint8_t a = (y > 0)   ? fb_get_pixel(picoFb, x, y - 1) : 0;
            uint8_t b = (y < 128) ? fb_get_pixel(picoFb, x, y)     : 0;
            bool edge = per_color
                ? (a != b && (a != 0 || b != 0))
                : (is_bg_color(a, mode) != is_bg_color(b, mode));
            if (edge) {
                if (run_start < 0) run_start = x;
            } else if (run_start >= 0) {
                if (x - run_start >= min_len && segs < max_segs) {
                    int vy = p8_to_vy(y);
                    vpy_draw_line(p8_to_vx(run_start), vy, p8_to_vx(x), vy, bright);
                    segs++;
                }
                run_start = -1;
            }
        }
        if (run_start >= 0 && (128 - run_start) >= min_len && segs < max_segs) {
            int vy = p8_to_vy(y);
            vpy_draw_line(p8_to_vx(run_start), vy, p8_to_vx(128), vy, bright);
            segs++;
        }
    }

    // 2. Vertical edges (between col x-1 and col x)
    for (int x = 0; x <= 128 && segs < max_segs; x++) {
        int run_start = -1;
        for (int y = 0; y < 128; y++) {
            uint8_t a = (x > 0)   ? fb_get_pixel(picoFb, x - 1, y) : 0;
            uint8_t b = (x < 128) ? fb_get_pixel(picoFb, x, y)     : 0;
            bool edge = per_color
                ? (a != b && (a != 0 || b != 0))
                : (is_bg_color(a, mode) != is_bg_color(b, mode));
            if (edge) {
                if (run_start < 0) run_start = y;
            } else if (run_start >= 0) {
                if (y - run_start >= min_len && segs < max_segs) {
                    int vx = p8_to_vx(x);
                    vpy_draw_line(vx, p8_to_vy(run_start), vx, p8_to_vy(y), bright);
                    segs++;
                }
                run_start = -1;
            }
        }
        if (run_start >= 0 && (128 - run_start) >= min_len && segs < max_segs) {
            int vx = p8_to_vx(x);
            vpy_draw_line(vx, p8_to_vy(run_start), vx, p8_to_vy(128), bright);
            segs++;
        }
    }
    return segs;
}

// ---- Host class implementation ----

Host::Host(int, int) {
    currKDown = 0;
    currKHeld = 0;
    _cartDirectory = "roms/pico8/";
    setUpPaletteColors();
}

void Host::setUpPaletteColors() {
    _paletteColors[0]  = COLOR_00; _paletteColors[1]  = COLOR_01;
    _paletteColors[2]  = COLOR_02; _paletteColors[3]  = COLOR_03;
    _paletteColors[4]  = COLOR_04; _paletteColors[5]  = COLOR_05;
    _paletteColors[6]  = COLOR_06; _paletteColors[7]  = COLOR_07;
    _paletteColors[8]  = COLOR_08; _paletteColors[9]  = COLOR_09;
    _paletteColors[10] = COLOR_10; _paletteColors[11] = COLOR_11;
    _paletteColors[12] = COLOR_12; _paletteColors[13] = COLOR_13;
    _paletteColors[14] = COLOR_14; _paletteColors[15] = COLOR_15;
    for (int i = 16; i < 128; i++) _paletteColors[i] = {0, 0, 0, 0};
    _paletteColors[128] = COLOR_128; _paletteColors[129] = COLOR_129;
    _paletteColors[130] = COLOR_130; _paletteColors[131] = COLOR_131;
    _paletteColors[132] = COLOR_132; _paletteColors[133] = COLOR_133;
    _paletteColors[134] = COLOR_134; _paletteColors[135] = COLOR_135;
    _paletteColors[136] = COLOR_136; _paletteColors[137] = COLOR_137;
    _paletteColors[138] = COLOR_138; _paletteColors[139] = COLOR_139;
    _paletteColors[140] = COLOR_140; _paletteColors[141] = COLOR_141;
    _paletteColors[142] = COLOR_142; _paletteColors[143] = COLOR_143;
}

Color *Host::GetPaletteColors() { return _paletteColors; }
void Host::oneTimeSetup(Audio *) {}
void Host::oneTimeCleanup() {}
void Host::unpackCarts() {}
void Host::setTargetFps(int) {}
void Host::changeStretch() {}
void Host::forceStretch(StretchOption s) { stretch = s; }
bool Host::shouldQuit() { return quit != 0; }
bool Host::shouldRunMainLoop() { return quit == 0; }
void Host::waitForTargetFps() {}

InputState_t Host::scanInput() {
    return InputState_t{g_vecpico8_kdown, g_vecpico8_kheld, 0, 0, 0, false, ""};
}

void Host::drawFrame(uint8_t *picoFb, uint8_t *, uint8_t) {
    vecpico8_render_fb_to_vectrex(picoFb);
}

bool Host::shouldFillAudioBuff() { return false; }
void *Host::getAudioBufferPointer() { return nullptr; }
size_t Host::getAudioBufferSize() { return 0; }
void Host::playFilledAudioBuffer() {}

double Host::deltaTMs() { return 20.0; }

std::vector<std::string> Host::listcarts() {
    std::vector<std::string> out;
    uvm2_sd_dir d;
    if (!uvm2_sd_dir_open(_cartDirectory.c_str(), &d)) return out;
    char name[96];
    uint32_t sz = 0;
    int t;
    while ((t = uvm2_sd_dir_next(&d, name, sizeof(name), &sz)) != UVM2_SD_DIR_END) {
        if (t == UVM2_SD_DIR_FILE && isCartFile(name)) {
            out.push_back(std::string(name));
        }
    }
    uvm2_sd_dir_close(&d);
    return out;
}

std::vector<std::string> Host::listdirs() { return {}; }
void Host::overrideLogFilePrefix(const char *p) { _logFilePrefix = p ? p : ""; }
const char *Host::logFilePrefix() { return _logFilePrefix.c_str(); }
std::string Host::customBiosLua() { return ""; }

std::string Host::getCartDataFile(std::string cartDataKey) {
    return std::string(".conf/p8_") + cartDataKey + ".dat";
}

std::string Host::getCartDataFileContents(std::string cartDataKey) {
    return get_file_contents(getCartDataFile(cartDataKey));
}

void Host::saveCartData(std::string cartDataKey, std::string contents) {
    std::string path = getCartDataFile(cartDataKey);
    uvm2_sd_write(path.c_str(),
                  reinterpret_cast<const unsigned char *>(contents.data()),
                  static_cast<uint32_t>(contents.size()));
}

size_t Host::getFileContents(std::string fileName, char *buffer) {
    if (!buffer) return 0;
    uint32_t n = uvm2_sd_read(fileName.c_str(),
                              reinterpret_cast<unsigned char *>(buffer),
                              65536);
    return static_cast<size_t>(n);
}

void Host::writeBufferToFile(std::string path, char *buffer, size_t length) {
    if (!buffer || length == 0) return;
    uvm2_sd_write(path.c_str(),
                  reinterpret_cast<const unsigned char *>(buffer),
                  static_cast<uint32_t>(length));
}

std::string Host::getCartDirectory() { return _cartDirectory; }
void Host::setCartDirectory(std::string d) { _cartDirectory = d; }
int Host::getSetting(std::string) { return 0; }
void Host::setSetting(std::string, int) {}
void Host::loadSettingsIni() {}
void Host::saveSettingsIni() {}
void Host::setPlatformParams(int, int, uint32_t, uint32_t, uint32_t,
                             std::string logFilePrefix,
                             std::string customBiosLua,
                             std::string cartDirectory) {
    _logFilePrefix = logFilePrefix;
    _customBiosLua = customBiosLua;
    _cartDirectory = cartDirectory;
}
