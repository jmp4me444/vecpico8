// main.cpp — VECPICO8: fake-08 PICO-8 emulator for Vectrex UVMC2 (RP2350)
#include <cstring>
#include <cstdio>
#include <string>

#include "vm.h"
#include "PicoRam.h"
#include "Audio.h"
#include "host.h"
#include "hostVmShared.h"

extern "C" {
#include "vpy.h"
#include "uvm2_led.h"
#include "pico/bootrom.h"
}

extern int g_vecpico8_bg_mode;
extern uint8_t g_vecpico8_kdown;
extern uint8_t g_vecpico8_kheld;
extern int vecpico8_render_fb_to_vectrex(const uint8_t *picoFb);

// Built-in PICO-8 Lua demo cart (Breakout)
static const char BUILTIN_DEMO_CART[] =
"pico-8 cartridge // http://www.pico-8.com\n"
"version 32\n"
"__lua__\n"
"x=64 y=96 bx=64 by=64 bdx=2 bdy=-2 score=0\n"
"bricks={}\n"
"for r=0,3 do\n"
" for c=0,7 do\n"
"  add(bricks,{x=8+c*14,y=14+r*9,alive=true})\n"
" end\n"
"end\n"
"function _update()\n"
" if btn(0) then x=max(14,x-3) end\n"
" if btn(1) then x=min(114,x+3) end\n"
" bx+=bdx by+=bdy\n"
" if bx<4 or bx>123 then bdx=-bdx end\n"
" if by<4 then bdy=-bdy end\n"
" if by>124 then bx=64 by=64 bdy=-2 end\n"
" if by>=y-3 and by<=y+3 and abs(bx-x)<14 then\n"
"  bdy=-abs(bdy)\n"
"  bdx=(bx-x)/5\n"
" end\n"
" for b in all(bricks) do\n"
"  if b.alive and bx>=b.x and bx<=b.x+11 and by>=b.y and by<=b.y+6 then\n"
"   b.alive=false bdy=-bdy score+=10\n"
"  end\n"
" end\n"
"end\n"
"function _draw()\n"
" cls(0)\n"
" rect(1,1,126,126,7)\n"
" for b in all(bricks) do\n"
"  if b.alive then rectfill(b.x,b.y,b.x+10,b.y+5,11) end\n"
" end\n"
" rectfill(x-12,y,x+12,y+3,7)\n"
" circfill(bx,by,2,10)\n"
"end\n";

static bool s_in_game = false;
static char s_status[48] = "B4:RUN  1+2+3+4:MENU";

static Host    *s_host  = nullptr;
static PicoRam *s_ram   = nullptr;
static Audio   *s_audio = nullptr;
static Vm      *s_vm    = nullptr;

static uint8_t s_prev_keys = 0;
static int s_b4_prev = 1;
static int s_b2_prev = 1;
static int s_frame_count = 0;

static void reboot_to_uvmc2_menu(void) {
    rom_reboot(0x100, 10, 0, 0);
    while (1) {}
}

alignas(8) static uint8_t s_lua_stack[12288];

static void __attribute__((noinline)) call_on_lua_stack(void (*fn)(void)) {
    uintptr_t bot = reinterpret_cast<uintptr_t>(s_lua_stack);
    uintptr_t top = (bot + sizeof(s_lua_stack)) & ~uintptr_t(7);
    __asm__ volatile(
        "mrs  r4, msplim\n"
        "mov  r5, sp\n"
        "msr  msplim, %0\n"
        "mov  sp, %1\n"
        "blx  %2\n"
        "mov  sp, r5\n"
        "msr  msplim, r4\n"
        :
        : "r"(bot), "r"(top), "r"(fn)
        : "r0", "r1", "r2", "r3", "r4", "r5", "r12", "lr", "cc", "memory"
    );
}

static volatile bool s_load_ok = false;

static void do_init_vm_on_big_stack(void) {
    if (!s_vm) s_vm = new Vm(s_host, s_ram, nullptr, nullptr, s_audio);
}

static void do_load_demo_on_big_stack(void) {
    s_load_ok = s_vm->LoadCart(reinterpret_cast<const unsigned char *>(BUILTIN_DEMO_CART),
                               sizeof(BUILTIN_DEMO_CART) - 1, false);
}

static void do_vm_run_on_big_stack(void) {
    if (s_vm) s_vm->vm_run();
}

static void do_step_on_big_stack(void) {
    if (s_vm) s_vm->Step();
}

static bool launch_demo(void) {
    if (!s_host)  s_host  = new Host(128, 128);
    if (!s_ram)   s_ram   = new PicoRam();
    if (!s_audio) s_audio = new Audio(s_ram);
    if (!s_host || !s_ram || !s_audio) {
        std::snprintf(s_status, sizeof(s_status), "OUT OF MEMORY (STEP 1)");
        return false;
    }

    call_on_lua_stack(do_init_vm_on_big_stack);
    if (!s_vm) {
        std::snprintf(s_status, sizeof(s_status), "OUT OF MEMORY (VM)");
        return false;
    }

    s_load_ok = false;
    call_on_lua_stack(do_load_demo_on_big_stack);

    if (s_load_ok) {
        call_on_lua_stack(do_vm_run_on_big_stack);
        s_in_game = true;
        s_prev_keys = 0;
        s_frame_count = 0;
        uvm2_led_status(UVM2_STATUS_RUNNING);
    } else {
        std::snprintf(s_status, sizeof(s_status), "LOAD FAILED");
    }
    return s_load_ok;
}

static void setup_app(void) {
    s_b4_prev = 1;
    s_b2_prev = 1;
}

static void loop_app(void) {
    int b1 = vpy_j1_button(1);
    int b2 = vpy_j1_button(2);
    int b3 = vpy_j1_button(3);
    int b4 = vpy_j1_button(4);

    // Universal UVMC2 return-to-menu combo: Buttons 1 + 2 + 3 + 4 together
    if (b1 && b2 && b3 && b4) {
        reboot_to_uvmc2_menu();
    }

    int jx = vpy_j1_x();
    int jy = vpy_j1_y();

    if (!s_in_game) {
        vpy_print_text(-88, 108, "VECPICO8");
        vpy_draw_line(-105, 94, 105, 94, 60);
        vpy_print_text(-104, 56, ">");
        vpy_print_text(-88, 56, "DEMO BREAKOUT");
        vpy_draw_line(-105, -86, 105, -86, 60);
        vpy_print_text(-104, -104, s_status);

        if (b4 && !s_b4_prev) {
            launch_demo();
        }
        s_b4_prev = b4;
        s_b2_prev = b2;
        return;
    }

    // In-game: Buttons 1 + 2 returns to menu
    if (b1 && b2) {
        if (s_vm) s_vm->CloseCart();
        s_in_game = false;
        s_b4_prev = 1;
        s_b2_prev = 1;
        std::snprintf(s_status, sizeof(s_status), "B4:RUN  1+2+3+4:MENU");
        return;
    }

    // Button 2 tap cycles vectorizer background filter (Black / Dark / Per-Color)
    if (b2 && !s_b2_prev) {
        g_vecpico8_bg_mode = (g_vecpico8_bg_mode + 1) % 3;
    }
    s_b2_prev = b2;

    // Map Vectrex controller -> PICO-8 input bitmask
    uint8_t held = 0;
    if (jx < -36) held |= P8_KEY_LEFT;
    if (jx >  36) held |= P8_KEY_RIGHT;
    if (jy >  36) held |= P8_KEY_UP;
    if (jy < -36) held |= P8_KEY_DOWN;
    if (b3)       held |= P8_KEY_O;
    if (b4)       held |= P8_KEY_X;
    if (b1)       held |= P8_KEY_PAUSE;

    g_vecpico8_kdown = held & static_cast<uint8_t>(~s_prev_keys);
    g_vecpico8_kheld = held;
    s_prev_keys = held;

    // Step one PICO-8 frame and render its 128x128 framebuffer to Vectrex vectors
    if (s_vm) {
        s_frame_count++;
        call_on_lua_stack(do_step_on_big_stack);
        int segs = vecpico8_render_fb_to_vectrex(s_vm->GetPicoInteralFb());
        if (segs == 0 && s_frame_count > 10) {
            std::string err = s_vm->GetBiosError();
            if (!err.empty()) {
                char eb[32];
                size_t n = 0;
                for (; n < err.size() && n < 28; n++) {
                    char c = err[n];
                    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
                    eb[n] = (c >= 32 && c < 127) ? c : ' ';
                }
                eb[n] = '\0';
                vpy_print_text(-104, 0, eb);
            }
        }
    }
}

namespace __gnu_cxx {
void __verbose_terminate_handler() {
    for (;;) uvm2_led_rgb(0, 0, 255); // SOLID BLUE = C++ OOM / std::terminate
}
}

extern "C" {
void *__dso_handle = nullptr;
void _fini(void) {}

int uvm2_game_main(void) {
    vpy_run(setup_app, loop_app);
    return 0;
}
}
