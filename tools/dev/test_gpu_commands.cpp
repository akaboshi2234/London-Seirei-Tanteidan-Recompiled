// Differential test: current src/runtime/gpu/commands.inc must produce the
// same VRAM and register state as the pre-optimisation reference
// (tools/dev/gpu_commands_reference.inc, the v0.5.1 implementation) for random
// GP0 command streams covering every raster path:
//   triangles (flat/gouraud x textured/untextured x unmod/blend, all four
//   blend modes, quads), textured and fixed-size rectangles, 0x02/0x60-0x63
//   fills, lines/polylines, VRAM copy (0x80) and CPU->VRAM (0xA0), with random
//   draw env (clip, offset, texture page, blend mode), coordinates on screen,
//   at the wrap edges and over the full PS1 coordinate range.
//
// Build and run from the repository root:
//   c++ -O2 -std=gnu++20 -o /tmp/test_gpu_commands tools/dev/test_gpu_commands.cpp
//   /tmp/test_gpu_commands [iters=100] [seed=1] [fullclip]
// Exit code 0 means byte-identical output in every sampled scene.
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <algorithm>
#include <initializer_list>
#include <vector>
#include <random>
#include <string>

typedef int32_t I; typedef uint32_t U;
enum Result { Running, Missing, Unknown, Syscall, Break, Address, Overflow, Limit, Stop, Host };
struct Machine;
static void observePacket(const Machine&) {}
static thread_local const uint16_t* textureSource = nullptr;

struct Machine {
    U env[8], packet[16], used, needed;
    U commands, lastGP0;
    int fault; U bad;
    U dma[28]{}; U dicr = 0;
    U read(U, U, bool = false) { return 0; }
    void store(U, U, U) {}
#include "gpu_commands_reference.inc"
};

namespace current {
struct CurrentMachine;
static void observePacket(const CurrentMachine&) {}
struct CurrentMachine {
    U env[8], packet[16], used, needed;
    U commands, lastGP0;
    int fault; U bad;
    U dma[28]{}; U dicr = 0;
    U read(U, U, bool = false) { return 0; }
    void store(U, U, U) {}
#include "../../src/runtime/gpu/commands.inc"
};
}

static Machine refM;
static current::CurrentMachine curM;
static uint16_t initVram[1024 * 512];

static void resetBoth() {
    memset(&refM, 0, sizeof(refM));
    memset(&curM, 0, sizeof(curM));
    memcpy(refM.vram, initVram, sizeof(initVram));
    memcpy(curM.vram, initVram, sizeof(initVram));
    refM.env[3] = 0; curM.env[3] = 0;
    refM.env[4] = 1023 | (511 << 10); curM.env[4] = 1023 | (511 << 10);
}

static void feed(const std::vector<U>& w) {
    for (U x : w) { refM.gp0(x); curM.gp0(x); }
}

static long compareState(int iter, const char* cat, int* printed) {
    long diffs = 0;
    for (int i = 0; i < 1024 * 512; i++) {
        if (refM.vram[i] != curM.vram[i]) {
            if (*printed < 6) {
                printf("DIFF %s iter=%d vram[%d] (x=%d,y=%d) ref=%04x cur=%04x\n",
                       cat, iter, i, i % 1024, i / 1024, refM.vram[i], curM.vram[i]);
                (*printed)++;
            }
            diffs++;
        }
    }
    for (int e = 1; e < 8; e++)
        if (refM.env[e] != curM.env[e]) {
            if (*printed < 6) { printf("DIFF %s iter=%d env[%d] ref=%x cur=%x\n", cat, iter, e, refM.env[e], curM.env[e]); (*printed)++; }
            diffs++;
        }
    if (refM.fault != curM.fault) { printf("DIFF %s iter=%d fault ref=%d cur=%d\n", cat, iter, refM.fault, curM.fault); diffs++; }
    return diffs;
}

static U xy(I x, I y) { return (U(x) & 0xffff) | ((U(y) & 0xffff) << 16); }

struct Ctx {
    std::mt19937 rng;
    int R(int n) { return int(rng() % unsigned(n)); }
    I coordX() {
        switch (R(5)) {
        case 0: return R(420) - 50;
        case 1: return 1000 + R(60) - 20;
        case 2: return -20 + R(40);
        case 3: return R(1024);
        default: return R(4090) - 2045;
        }
    }
    I coordY() {
        switch (R(5)) {
        case 0: return R(340) - 50;
        case 1: return 490 + R(40) - 20;
        case 2: return -20 + R(40);
        case 3: return R(512);
        default: return R(4090) - 2045;
        }
    }
};

static bool gFullClip = false;
static void envPrefix(Ctx& c, std::vector<U>& w) {
    int x0 = c.R(1024), y0 = c.R(512), x1 = c.R(1024), y1 = c.R(512);
    if (gFullClip) { x0 = 0; y0 = 0; x1 = 1023; y1 = 511; }
    if (c.R(4) != 0) {
        if (x1 < x0) std::swap(x0, x1);
        if (y1 < y0) std::swap(y0, y1);
        if (!gFullClip && c.R(2) && x1 > x0 + 1) { x0 += c.R(x1 - x0); }
        if (!gFullClip && c.R(2) && y1 > y0 + 1) { y0 += c.R(y1 - y0); }
    }
    w.push_back(0xE1000000u | c.R(512) | (c.R(4) << 5) | (c.R(2) << 10) | (c.R(2) << 11) | (c.R(2) << 12));
    w.push_back(0xE3000000u | U(x0) | (U(y0 & 511) << 10));
    w.push_back(0xE4000000u | U(x1) | (U(y1 & 511) << 10));
    if (!gFullClip && c.R(2)) w.push_back(0xE5000000u | U((c.R(640) - 320) & 0x7ff) | (U((c.R(480) - 240) & 0x7ff) << 11));
    else w.push_back(0xE5000000u);
}

static std::vector<U> triangleCmd(Ctx& c, int op) {
    bool textured = op & 4, gouraud = op & 16, quad = op & 8;
    int nv = quad ? 4 : 3;
    std::vector<U> w;
    w.reserve(1 + nv * 3);
    w.push_back(U(op) << 24 | U(c.rng() & 0xffffff));
    for (int i = 0; i < nv; i++) {
        int x = c.coordX(), y = c.coordY();
        w.push_back(xy(x, y));
        if (textured) w.push_back(U(c.R(256)) | (U(c.R(256)) << 8) | (U(c.R(256)) << 16) | (U(c.rng() & 0x1ff) << 16));
        if (gouraud && i + 1 < nv) w.push_back(U(c.rng() & 0xffffff));
    }
    return w;
}

int main(int argc, char** argv) {
    int iters = argc > 1 ? atoi(argv[1]) : 100;
    unsigned seed = argc > 2 ? unsigned(atoi(argv[2])) : 1;
    gFullClip = argc > 3 && std::string(argv[3]) == "fullclip";
    Ctx c{std::mt19937(seed)};
    for (size_t i = 0; i < sizeof(initVram) / 2; i++) initVram[i] = uint16_t(c.rng());

    const char* names[] = {
        "tri_flat_opaque", "tri_flat_blend", "tri_tex_flat_plain", "tri_tex_flat_unmod",
        "tri_tex_flat_blend", "tri_tex_flat_blend_unmod", "tri_gouraud_flat", "tri_gouraud_blend",
        "tri_tex_gouraud_plain", "tri_tex_gouraud_unmod", "tri_tex_gouraud_blend", "tri_tex_gouraud_blend_unmod",
        "texrect_64_67", "sprite_68_7f", "fill_02", "fill_60_63", "line_40_5f", "copy_80", "cpu2vram_a0"
    };
    const int NCAT = int(sizeof(names) / sizeof(names[0]));
    std::vector<long> catDiffs(NCAT, 0);
    std::vector<int> catScenes(NCAT, 0);
    std::vector<int> catActive(NCAT, 0);
    int printed = 0;
    for (int it = 0; it < iters; it++) {
        for (int cat = 0; cat < NCAT; cat++) {
            resetBoth();
            std::vector<U> w;
            envPrefix(c, w);
            int repeat = 1 + c.R(3);
            for (int r = 0; r < repeat; r++) {
                switch (cat) {
                case 0: { auto t = triangleCmd(c, 0x20 + c.R(1)); w.insert(w.end(), t.begin(), t.end()); } break;
                case 1: { auto t = triangleCmd(c, 0x22 + c.R(2)); w.insert(w.end(), t.begin(), t.end()); } break;
                case 2: { auto t = triangleCmd(c, 0x24); w.insert(w.end(), t.begin(), t.end()); } break;
                case 3: { auto t = triangleCmd(c, 0x25); w.insert(w.end(), t.begin(), t.end()); } break;
                case 4: { auto t = triangleCmd(c, 0x26); w.insert(w.end(), t.begin(), t.end()); } break;
                case 5: { auto t = triangleCmd(c, 0x27); w.insert(w.end(), t.begin(), t.end()); } break;
                case 6: { auto t = triangleCmd(c, 0x30); w.insert(w.end(), t.begin(), t.end()); } break;
                case 7: { auto t = triangleCmd(c, 0x32); w.insert(w.end(), t.begin(), t.end()); } break;
                case 8: { auto t = triangleCmd(c, 0x34); w.insert(w.end(), t.begin(), t.end()); } break;
                case 9: { auto t = triangleCmd(c, 0x35); w.insert(w.end(), t.begin(), t.end()); } break;
                case 10: { auto t = triangleCmd(c, 0x36); w.insert(w.end(), t.begin(), t.end()); } break;
                case 11: { auto t = triangleCmd(c, 0x37); w.insert(w.end(), t.begin(), t.end()); } break;
                case 12: {
                    int op = 0x64 + c.R(4);
                    w.push_back(U(op) << 24 | U(c.rng() & 0xffffff));
                    w.push_back(xy(c.coordX(), c.coordY()));
                    w.push_back(U(c.R(256)) | (U(c.R(256)) << 8) | (U(c.rng() & 0x7fff) << 16));
                    w.push_back(U(c.R(80)) | (U(c.R(80)) << 16));
                } break;
                case 13: {
                    int op = 0x68 + c.R(0x18);
                    w.push_back(U(op) << 24 | U(c.rng() & 0xffffff));
                    w.push_back(xy(c.coordX(), c.coordY()));
                    if (op & 4) w.push_back(U(c.R(1000)) | (U(c.R(1000)) << 16));
                } break;
                case 14: {
                    w.push_back(0x02000000u | U(c.rng() & 0xffffff));
                    w.push_back(xy(c.coordX(), c.coordY()));
                    int ww = c.R(4) == 0 ? c.R(1024) : c.R(80), hh = c.R(4) == 0 ? c.R(520) : c.R(80);
                    w.push_back(U(ww) | (U(hh) << 16));
                } break;
                case 15: {
                    int op = 0x60 + c.R(4);
                    w.push_back(U(op) << 24 | U(c.rng() & 0xffffff));
                    w.push_back(xy(c.coordX(), c.coordY()));
                    w.push_back(U(c.R(90)) | (U(c.R(90)) << 16));
                } break;
                case 16: {
                    static const int ops[4] = {0x40, 0x42, 0x50, 0x52};
                    int op = ops[c.R(4)];
                    w.push_back(U(op) << 24 | U(c.rng() & 0xffffff));
                    w.push_back(xy(c.coordX(), c.coordY()));
                    w.push_back(xy(c.coordX(), c.coordY()));
                    if ((op & 0xfd) == 0x50) w.push_back(U(c.rng() & 0xffffff));
                } break;
                case 17: {
                    w.push_back(0x80000000u);
                    w.push_back(xy(c.R(4) ? 1000 + c.R(40) : c.R(1024), c.R(4) ? 490 + c.R(30) : c.R(512)));
                    w.push_back(xy(c.R(4) ? 1000 + c.R(40) : c.R(1024), c.R(4) ? 490 + c.R(30) : c.R(512)));
                    w.push_back(U(c.R(60)) | (U(c.R(60)) << 16));
                } break;
                case 18: {
                    w.push_back(0xA0000000u);
                    w.push_back(xy(c.R(4) ? 1000 + c.R(30) : c.R(1024), c.R(4) ? 490 + c.R(30) : c.R(512)));
                    int ww = 1 + c.R(15), hh = 1 + c.R(15);
                    w.push_back(U(ww) | (U(hh) << 16));
                    for (int k = 0; k < (ww * hh + 1) / 2; k++) w.push_back(U(c.rng()));
                } break;
                }
            }
            feed(w);
            if (memcmp(refM.vram, initVram, sizeof(initVram)) != 0) catActive[cat]++;
            long d = compareState(it, names[cat], &printed);
            if (d) { catScenes[cat]++; catDiffs[cat] += d; }
        }
    }
    long total = 0, scenes = 0;
    printf("seed=%u iters=%d%s\n", seed, iters, gFullClip ? " fullclip" : "");
    for (int cat = 0; cat < NCAT; cat++) {
        printf("  %-28s active=%d scenes=%d pixel_diffs=%ld\n", names[cat], catActive[cat], catScenes[cat], catDiffs[cat]);
        total += catDiffs[cat]; scenes += catScenes[cat];
    }
    printf("scenes with differences: %ld, pixel/state diffs: %ld\n", scenes, total);
    return scenes ? 1 : 0;
}
