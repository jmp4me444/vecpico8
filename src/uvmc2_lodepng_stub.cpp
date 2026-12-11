// uvmc2_lodepng_stub.cpp — lightweight PSRAM-backed 160x205 RGBA .p8.png decoder for UVMC2 (RP2350)
// Uses uncached PSRAM (0x15000000..0x150E0000) via byte-safe accesses -> 0 bytes of internal SRAM heap!
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "lodepng.h"

extern "C" {
#include "uvm2_sd.h"
extern int uvm2_psram_ready;
}

// Uncached PSRAM scratch regions (zero-error per uvm2_draw.c/uvm2_romzip.c, byte-safe)
static volatile uint8_t *const PSRAM_FILE_BUF = reinterpret_cast<volatile uint8_t *>(0x15000000u); // 256 KB
static volatile uint8_t *const PSRAM_IDAT_BUF = reinterpret_cast<volatile uint8_t *>(0x15040000u); // 192 KB
static volatile uint8_t *const PSRAM_RAW_BUF  = reinterpret_cast<volatile uint8_t *>(0x15070000u); // 192 KB
static volatile uint8_t *const PSRAM_CART_BUF = reinterpret_cast<volatile uint8_t *>(0x150C0000u); // 36 KB

static constexpr uint32_t MAX_PNG_FILE = 256u * 1024u;
static constexpr uint32_t MAX_IDAT_LEN = 192u * 1024u;
static constexpr uint32_t MAX_RAW_LEN  = 192u * 1024u;

// ---- Minimal RFC 1951 DEFLATE (zlib) inflater ----
struct HuffTable {
    uint16_t count[16];
    uint16_t symbol[288];
};

struct BitReader {
    const volatile uint8_t *src;
    uint32_t len;
    uint32_t pos;
    uint32_t bitbuf;
    int bitcnt;

    uint32_t bits(int n) {
        while (bitcnt < n) {
            uint8_t b = (pos < len) ? src[pos++] : 0;
            bitbuf |= static_cast<uint32_t>(b) << bitcnt;
            bitcnt += 8;
        }
        uint32_t val = bitbuf & ((1u << n) - 1u);
        bitbuf >>= n;
        bitcnt -= n;
        return val;
    }

    void align_byte() {
        bitbuf = 0;
        bitcnt = 0;
    }

    uint8_t read_byte_aligned() {
        return (pos < len) ? src[pos++] : 0;
    }
};

static bool build_huff(HuffTable &t, const uint8_t *lengths, int n) {
    uint16_t offs[16];
    for (int i = 0; i < 16; i++) t.count[i] = 0;
    for (int i = 0; i < n; i++) {
        if (lengths[i] >= 16) return false;
        t.count[lengths[i]]++;
    }
    if (t.count[0] == n) return true;
    int left = 1;
    for (int len = 1; len <= 15; len++) {
        left <<= 1;
        left -= t.count[len];
        if (left < 0) return false;
    }
    offs[1] = 0;
    for (int len = 1; len < 15; len++) {
        offs[len + 1] = offs[len] + t.count[len];
    }
    for (int sym = 0; sym < n; sym++) {
        if (lengths[sym] != 0) {
            t.symbol[offs[lengths[sym]]++] = static_cast<uint16_t>(sym);
        }
    }
    return true;
}

static int decode_huff(BitReader &br, const HuffTable &t) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= 15; len++) {
        code |= static_cast<int>(br.bits(1));
        int cnt = t.count[len];
        if (code - cnt < first) {
            return t.symbol[index + (code - first)];
        }
        index += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
    }
    return -1;
}

static bool inflate_zlib(const volatile uint8_t *src, uint32_t src_len,
                         volatile uint8_t *dst, uint32_t dst_cap, uint32_t &dst_out) {
    if (src_len < 6) return false;
    uint8_t cmf = src[0];
    uint8_t flg = src[1];
    if ((cmf & 0x0Fu) != 8u) return false;
    if (((static_cast<uint32_t>(cmf) << 8) | flg) % 31u != 0u) return false;
    uint32_t start = 2;
    if (flg & 0x20u) start += 4; // FDICT
    if (start >= src_len) return false;

    static const uint16_t len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t len_extra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t dist_extra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const uint8_t clen_order[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };

    BitReader br{src, src_len, start, 0, 0};
    dst_out = 0;

    HuffTable lit_tab, dist_tab;
    uint8_t lengths[288 + 32];

    bool bfinal = false;
    while (!bfinal) {
        bfinal = (br.bits(1) != 0);
        uint32_t btype = br.bits(2);
        if (btype == 0) {
            br.align_byte();
            uint16_t len  = static_cast<uint16_t>(br.read_byte_aligned() | (br.read_byte_aligned() << 8));
            uint16_t nlen = static_cast<uint16_t>(br.read_byte_aligned() | (br.read_byte_aligned() << 8));
            if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) return false;
            if (dst_out + len > dst_cap) return false;
            for (uint16_t i = 0; i < len; i++) {
                dst[dst_out++] = br.read_byte_aligned();
            }
        } else if (btype == 1 || btype == 2) {
            if (btype == 1) {
                for (int i = 0;   i <= 143; i++) lengths[i] = 8;
                for (int i = 144; i <= 255; i++) lengths[i] = 9;
                for (int i = 256; i <= 279; i++) lengths[i] = 7;
                for (int i = 280; i <= 287; i++) lengths[i] = 8;
                if (!build_huff(lit_tab, lengths, 288)) return false;
                for (int i = 0; i < 32; i++) lengths[i] = 5;
                if (!build_huff(dist_tab, lengths, 32)) return false;
            } else {
                int hlit  = static_cast<int>(br.bits(5)) + 257;
                int hdist = static_cast<int>(br.bits(5)) + 1;
                int hclen = static_cast<int>(br.bits(4)) + 4;
                if (hlit > 286 || hdist > 30) return false;
                uint8_t clens[19];
                for (int i = 0; i < 19; i++) clens[i] = 0;
                for (int i = 0; i < hclen; i++) clens[clen_order[i]] = static_cast<uint8_t>(br.bits(3));
                HuffTable clen_tab;
                if (!build_huff(clen_tab, clens, 19)) return false;

                int idx = 0;
                int total = hlit + hdist;
                while (idx < total) {
                    int sym = decode_huff(br, clen_tab);
                    if (sym < 0) return false;
                    if (sym < 16) {
                        lengths[idx++] = static_cast<uint8_t>(sym);
                    } else {
                        uint8_t val = 0;
                        int rep = 0;
                        if (sym == 16) {
                            if (idx == 0) return false;
                            val = lengths[idx - 1];
                            rep = 3 + static_cast<int>(br.bits(2));
                        } else if (sym == 17) {
                            rep = 3 + static_cast<int>(br.bits(3));
                        } else {
                            rep = 11 + static_cast<int>(br.bits(7));
                        }
                        if (idx + rep > total) return false;
                        while (rep--) lengths[idx++] = val;
                    }
                }
                if (!build_huff(lit_tab, lengths, hlit)) return false;
                if (!build_huff(dist_tab, lengths + hlit, hdist)) return false;
            }

            for (;;) {
                int sym = decode_huff(br, lit_tab);
                if (sym < 0) return false;
                if (sym < 256) {
                    if (dst_out >= dst_cap) return false;
                    dst[dst_out++] = static_cast<uint8_t>(sym);
                } else if (sym == 256) {
                    break;
                } else {
                    int lidx = sym - 257;
                    if (lidx < 0 || lidx >= 29) return false;
                    uint32_t match_len = len_base[lidx] + br.bits(len_extra[lidx]);
                    int dsym = decode_huff(br, dist_tab);
                    if (dsym < 0 || dsym >= 30) return false;
                    uint32_t dist = dist_base[dsym] + br.bits(dist_extra[dsym]);
                    if (dist == 0 || dist > dst_out || dst_out + match_len > dst_cap) return false;
                    for (uint32_t i = 0; i < match_len; i++) {
                        dst[dst_out] = dst[dst_out - dist];
                        dst_out++;
                    }
                }
            }
        } else {
            return false;
        }
    }
    return true;
}

static inline uint32_t read_be32(const volatile uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
            static_cast<uint32_t>(p[3]);
}

static inline uint8_t paeth_pred(uint8_t a, uint8_t b, uint8_t c) {
    int p  = static_cast<int>(a) + static_cast<int>(b) - static_cast<int>(c);
    int pa = p - static_cast<int>(a); if (pa < 0) pa = -pa;
    int pb = p - static_cast<int>(b); if (pb < 0) pb = -pb;
    int pc = p - static_cast<int>(c); if (pc < 0) pc = -pc;
    if (pa <= pb && pa <= pc) return a;
    return (pb <= pc) ? b : c;
}

// Decodes a 160x205 8-bit RGBA .p8.png from SD into PSRAM_CART_BUF (32,800 bytes)
// Returns pointer to the 32,800-byte cart buffer (in PSRAM) on success, or nullptr on failure.
extern "C" const volatile uint8_t *uvm2_decode_p8_png_file(const char *path) {
    if (!path || uvm2_psram_ready != 1) return nullptr;
    if (path[0] == '/') path++;

    uint32_t fsize = uvm2_sd_read(path, const_cast<unsigned char *>(reinterpret_cast<const volatile unsigned char *>(PSRAM_FILE_BUF)), MAX_PNG_FILE);
    if (fsize < 33) return nullptr;

    // Verify PNG signature
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    for (int i = 0; i < 8; i++) {
        if (PSRAM_FILE_BUF[i] != sig[i]) return nullptr;
    }

    uint32_t width = 0, height = 0;
    uint8_t depth = 0, ctype = 0;
    uint32_t idat_len = 0;
    uint32_t pos = 8;

    while (pos + 12 <= fsize) {
        uint32_t clen = read_be32(PSRAM_FILE_BUF + pos);
        uint32_t tag  = read_be32(PSRAM_FILE_BUF + pos + 4);
        pos += 8;
        if (pos + clen + 4 > fsize) break;

        if (tag == 0x49484452u && clen >= 13) { // IHDR
            width  = read_be32(PSRAM_FILE_BUF + pos);
            height = read_be32(PSRAM_FILE_BUF + pos + 4);
            depth  = PSRAM_FILE_BUF[pos + 8];
            ctype  = PSRAM_FILE_BUF[pos + 9];
        } else if (tag == 0x49444154u) { // IDAT
            if (idat_len + clen > MAX_IDAT_LEN) return nullptr;
            for (uint32_t i = 0; i < clen; i++) {
                PSRAM_IDAT_BUF[idat_len++] = PSRAM_FILE_BUF[pos + i];
            }
        } else if (tag == 0x49454E44u) { // IEND
            break;
        }
        pos += clen + 4; // skip data + CRC
    }

    if (width != 160u || height != 205u || depth != 8u || ctype != 6u || idat_len == 0) {
        return nullptr;
    }

    uint32_t raw_len = 0;
    if (!inflate_zlib(PSRAM_IDAT_BUF, idat_len, PSRAM_RAW_BUF, MAX_RAW_LEN, raw_len)) {
        return nullptr;
    }

    const uint32_t stride = 160u * 4u; // 640 bytes
    if (raw_len < 205u * (stride + 1u)) return nullptr;

    // Unfilter scanlines in-place (row-by-row) and extract 2 LSBs per RGBA pixel
    uint8_t prev_row[640];
    uint8_t curr_row[640];
    std::memset(prev_row, 0, sizeof(prev_row));

    uint32_t out_idx = 0;
    for (uint32_t y = 0; y < 205u; y++) {
        const volatile uint8_t *src_row = PSRAM_RAW_BUF + y * (stride + 1u);
        uint8_t filter = src_row[0];
        const volatile uint8_t *in = src_row + 1;

        for (uint32_t x = 0; x < stride; x++) {
            uint8_t raw = in[x];
            uint8_t a = (x >= 4) ? curr_row[x - 4] : 0;
            uint8_t b = prev_row[x];
            uint8_t c = (x >= 4) ? prev_row[x - 4] : 0;
            uint8_t val = raw;
            if (filter == 1)      val = static_cast<uint8_t>(raw + a);
            else if (filter == 2) val = static_cast<uint8_t>(raw + b);
            else if (filter == 3) val = static_cast<uint8_t>(raw + ((static_cast<int>(a) + static_cast<int>(b)) >> 1));
            else if (filter == 4) val = static_cast<uint8_t>(raw + paeth_pred(a, b, c));
            curr_row[x] = val;
        }

        for (uint32_t px = 0; px < 160u; px++) {
            uint8_t r = curr_row[px * 4 + 0] & 3u;
            uint8_t g = curr_row[px * 4 + 1] & 3u;
            uint8_t b = curr_row[px * 4 + 2] & 3u;
            uint8_t a = curr_row[px * 4 + 3] & 3u;
            PSRAM_CART_BUF[out_idx++] = static_cast<uint8_t>((a << 6) | (r << 4) | (g << 2) | b);
        }

        std::memcpy(prev_row, curr_row, sizeof(prev_row));
    }

    return PSRAM_CART_BUF;
}

// ---- 2 MB Uncached PSRAM Allocator for z8lua (0x15200000 .. 0x15400000) ----
// Gives PICO-8 games a full 2 MB Lua heap (matching real PICO-8!) while keeping
// internal SRAM 100% free for C++ / Host / PicoRam / Cart.
struct PsramBlock {
    volatile uint32_t size;
    volatile uint32_t is_free;
    PsramBlock *volatile next;
    PsramBlock *volatile prev;
};

static constexpr uintptr_t PSRAM_LUA_BASE = 0x15200000u;
static constexpr size_t    PSRAM_LUA_SIZE = 2u * 1024u * 1024u; // 2 MB
static PsramBlock *s_lua_head = nullptr;
static int s_psram_lua_ok = -1; // -1=uninit, 0=fallback SRAM, 1=PSRAM active
static uint32_t s_ps_allocs = 0;
static uint32_t s_ps_fail_req = 0;
static uint32_t s_ps_blocks = 0;

static void psram_lua_init(void) {
    if (s_psram_lua_ok != -1) return;
    if (uvm2_psram_ready != 1) { s_psram_lua_ok = 0; return; }
    volatile uint32_t *probe = reinterpret_cast<volatile uint32_t *>(PSRAM_LUA_BASE);
    *probe = 0xA55A1234u;
    if (*probe != 0xA55A1234u) { s_psram_lua_ok = 0; return; }

    s_lua_head = reinterpret_cast<PsramBlock *>(PSRAM_LUA_BASE);
    s_lua_head->size    = static_cast<uint32_t>(PSRAM_LUA_SIZE - sizeof(PsramBlock));
    s_lua_head->is_free = 1;
    s_lua_head->next    = nullptr;
    s_lua_head->prev    = nullptr;
    s_psram_lua_ok = 1;
}

static void psram_free_block(PsramBlock *b) {
    b->is_free = 1;
    if (b->next && b->next->is_free) {
        PsramBlock *n = b->next;
        b->size += static_cast<uint32_t>(sizeof(PsramBlock)) + n->size;
        b->next = n->next;
        if (b->next) b->next->prev = b;
    }
    if (b->prev && b->prev->is_free) {
        PsramBlock *p = b->prev;
        p->size += static_cast<uint32_t>(sizeof(PsramBlock)) + b->size;
        p->next = b->next;
        if (p->next) p->next->prev = p;
    }
}

static void *psram_alloc_block(size_t req) {
    uint32_t steps = 0;
    for (PsramBlock *b = s_lua_head; b; b = b->next) {
        steps++;
        uint32_t bsz = b->size;
        if (b->is_free && bsz >= req) {
            if (bsz >= req + sizeof(PsramBlock) + 16u) {
                auto *nb = reinterpret_cast<PsramBlock *>(
                    reinterpret_cast<uint8_t *>(b + 1) + req);
                nb->size    = bsz - static_cast<uint32_t>(req) - static_cast<uint32_t>(sizeof(PsramBlock));
                nb->is_free = 1;
                nb->next    = b->next;
                nb->prev    = b;
                if (nb->next) nb->next->prev = nb;
                b->next = nb;
                b->size = static_cast<uint32_t>(req);
            }
            b->is_free = 0;
            s_ps_allocs++;
            return static_cast<void *>(b + 1);
        }
        if (steps > 20000u) break;
    }
    s_ps_fail_req = static_cast<uint32_t>(req);
    s_ps_blocks = steps;
    return nullptr;
}

extern "C" void *uvm2_psram_lua_alloc(void *, void *ptr, size_t osize, size_t nsize) {
    psram_lua_init();
    if (s_psram_lua_ok != 1) {
        if (nsize == 0) { std::free(ptr); return nullptr; }
        return std::realloc(ptr, nsize);
    }

    if (nsize == 0) {
        if (ptr) {
            PsramBlock *b = reinterpret_cast<PsramBlock *>(ptr) - 1;
            psram_free_block(b);
        }
        return nullptr;
    }

    size_t req = (nsize + 7u) & ~size_t(7u);
    if (!ptr) {
        return psram_alloc_block(req);
    }

    PsramBlock *b = reinterpret_cast<PsramBlock *>(ptr) - 1;
    if (req <= b->size) {
        return ptr;
    }
    if (b->next && b->next->is_free &&
        b->size + sizeof(PsramBlock) + b->next->size >= req) {
        PsramBlock *n = b->next;
        uint32_t combined = b->size + static_cast<uint32_t>(sizeof(PsramBlock)) + n->size;
        PsramBlock *after = n->next;
        if (combined >= req + sizeof(PsramBlock) + 16u) {
            auto *nb = reinterpret_cast<PsramBlock *>(
                reinterpret_cast<uint8_t *>(b + 1) + req);
            nb->size    = combined - static_cast<uint32_t>(req) - static_cast<uint32_t>(sizeof(PsramBlock));
            nb->is_free = 1;
            nb->next    = after;
            nb->prev    = b;
            if (after) after->prev = nb;
            b->next = nb;
            b->size = static_cast<uint32_t>(req);
        } else {
            b->size = combined;
            b->next = after;
            if (after) after->prev = b;
        }
        return ptr;
    }

    void *np = psram_alloc_block(req);
    if (!np) return nullptr;
    size_t copy_n = (osize < nsize) ? osize : nsize;
    volatile uint8_t *dst = static_cast<volatile uint8_t *>(np);
    const volatile uint8_t *src = static_cast<const volatile uint8_t *>(ptr);
    for (size_t i = 0; i < copy_n; i++) dst[i] = src[i];
    psram_free_block(b);
    return np;
}

extern "C" int uvm2_psram_lua_status(void) { return s_psram_lua_ok; }
extern "C" void uvm2_psram_lua_diag(uint32_t *allocs, uint32_t *fail_req, uint32_t *blocks) {
    if (allocs) *allocs = s_ps_allocs;
    if (fail_req) *fail_req = s_ps_fail_req;
    if (blocks) *blocks = s_ps_blocks;
}

// Keep lodepng stubs for unused overloads
const char *lodepng_error_text(unsigned) { return "PNG ERR"; }

namespace lodepng {
unsigned decode(std::vector<unsigned char> &, unsigned &, unsigned &,
                const unsigned char *, size_t, LodePNGColorType, unsigned) {
    return 1;
}
unsigned decode(std::vector<unsigned char> &, unsigned &, unsigned &,
                const std::string &, LodePNGColorType, unsigned) {
    return 1;
}
}
