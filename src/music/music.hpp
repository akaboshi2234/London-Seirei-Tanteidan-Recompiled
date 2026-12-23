// Music library and player for London Seirei Tanteidan Recompiled.
//
// The original disc stores all sound in SOUND.PAC, a container file whose
// entries hold one PsyQ "pBAV" VAB bank header, one or more "pQES" SEQ scores
// and one raw SPU-ADPCM VAG body. 27 entries hold real sequenced music (a
// multi-instrument VAB with a long SEQ that carries loop markers); the other
// 56 hold single sound effects / jingles. The disc has a single data track,
// so there is no CD-DA and no separate voice bank: voice and effects live in
// the other SOUND.PAC entries and in the one streaming movie (BANDAI.STR).
//
// The launcher extracts the music entries into a private local library (never
// in Git, never in a package) and plays the scores live through the same SPU
// mixer as the recompiled game runtime, reproducing what the game plays.
// Extraction is optional: any failure is reported without blocking play.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "json.hpp"
#include "picosha2.h"

namespace lmusic {
namespace fs = std::filesystem;
using json = nlohmann::json;
using S = std::string;
using U = uint32_t;
using I = int32_t;

inline uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline uint32_t be16(const uint8_t* p) { return (uint32_t(p[0]) << 8) | p[1]; }
inline uint32_t be24(const uint8_t* p) { return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2]; }
inline uint32_t be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

inline S utf(const fs::path& p) { auto u = p.u8string(); return S((const char*)u.data(), u.size()); }
inline fs::path u8p(const S& s) { return fs::path(std::u8string(s.begin(), s.end())); }
inline std::vector<uint8_t> readBytes(const fs::path& path, size_t limit) {
    std::error_code ec;
    auto size = fs::file_size(path, ec);
    if (ec || size > limit) throw std::runtime_error("Arquivo invalido ou grande demais: " + utf(path));
    std::vector<uint8_t> bytes(size);
    std::ifstream in(path, std::ios::binary);
    if (!in.read((char*)bytes.data(), std::streamsize(size))) throw std::runtime_error("Falha de leitura: " + utf(path));
    return bytes;
}
inline S readText(const fs::path& path, size_t limit) {
    auto bytes = readBytes(path, limit);
    return S(bytes.begin(), bytes.end());
}
inline void writeBytes(const fs::path& path, const void* data, size_t size) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write((const char*)data, std::streamsize(size));
    out.close();
    if (!out) throw std::runtime_error("Falha de escrita: " + utf(path));
}
inline S sha256Hex(const std::vector<uint8_t>& bytes) {
    return picosha2::hash256_hex_string(bytes.begin(), bytes.end());
}

// ---------------------------------------------------------------- SPU core
// Same mixer as src/runtime/spu/mixer.inc (the recompiled game's SPU). The
// sequencer programs its 24 voice registers exactly like PsyQ libsnd did.
struct Spu {
    uint8_t spu[0x200]{};
    uint8_t audioRam[524288]{};
#include "../runtime/spu/mixer.inc"
    void clearRegisters() {
        std::memset(spu, 0, sizeof spu);
        std::memset(voices, 0, sizeof voices);
        setSoundReg(0x180, 0x3fff); // main volume L
        setSoundReg(0x182, 0x3fff); // main volume R
    }
    int activeVoices() const {
        int n = 0;
        for (const auto& v : voices) if (v.stage) ++n;
        return n;
    }
};

// ---------------------------------------------------------------- VAB bank
struct Vab {
    struct Tone {
        uint8_t prior = 0, mode = 0, vol = 127, pan = 64;
        uint8_t center = 60, shift = 0, min = 0, max = 127;
        uint8_t pbmin = 0, pbmax = 0;
        uint16_t adsr1 = 0, adsr2 = 0;
        int vag = 0;
    };
    struct Prog { int tones = 0, mvol = 127, mpan = 64, page = 0; };
    bool ok = false;
    S error;
    int ps = 0, ts = 0, vs = 0, mvol = 127, pan = 64;
    uint32_t headSize = 0, bodyOffset = 0;
    std::vector<uint8_t> data;
    std::array<Prog, 128> progs{};
    std::vector<Tone> tones;        // pages * 16 entries
    std::vector<uint32_t> vagStart; // 1..vs byte offset inside the body

    bool parse(std::vector<uint8_t> bytes) {
        ok = false; data = std::move(bytes); tones.clear(); vagStart.clear();
        if (data.size() < 0x1020 || std::memcmp(data.data(), "pBAV", 4) != 0) { error = "VAB sem assinatura pBAV"; return false; }
        const uint8_t* h = data.data();
        ps = le16(h + 18); ts = le16(h + 20); vs = le16(h + 22);
        mvol = h[24]; pan = h[25];
        if (ps > 128 || ts > 512 || vs > 256) { error = "VAB com contagens invalidas"; return false; }
        headSize = 0x20 + 0x800 + uint32_t(ps) * 16 * 32 + 256 * 2;
        if (data.size() < headSize) { error = "VAB truncado"; return false; }
        bodyOffset = headSize;
        int rank = 0;
        for (int p = 0; p < 128; ++p) {
            const uint8_t* a = h + 0x20 + p * 16;
            Prog pr;
            pr.tones = a[0]; pr.mvol = a[1]; pr.mpan = a[4];
            pr.page = rank; // retail stores the rank before counting a used slot
            if (pr.tones > 0 && rank < ps) ++rank;
            progs[p] = pr;
        }
        tones.assign(size_t(ps) * 16, Tone{});
        for (int p = 0; p < 128; ++p) {
            if (progs[p].tones <= 0 || progs[p].page >= ps) continue;
            for (int t = 0; t < 16 && t < progs[p].tones; ++t) {
                const uint8_t* e = h + 0x820 + (size_t(progs[p].page) * 16 + t) * 32;
                Tone& o = tones[size_t(progs[p].page) * 16 + t];
                o.prior = e[0]; o.mode = e[1]; o.vol = e[2]; o.pan = e[3];
                o.center = e[4]; o.shift = e[5]; o.min = e[6]; o.max = e[7];
                o.pbmin = e[12]; o.pbmax = e[13];
                o.adsr1 = le16(e + 16); o.adsr2 = le16(e + 18);
                o.vag = int16_t(le16(e + 22));
            }
        }
        const uint8_t* table = h + headSize - 512;
        const uint32_t bodyLen = uint32_t(data.size()) - bodyOffset;
        vagStart.assign(size_t(vs) + 1, 0);
        uint64_t off = 0;
        for (int v = 0; v < vs; ++v) {
            // Size table is 1-indexed: entry 0 is a spacer, entries 1..vs are
            // sample sizes in 8-byte SPU units. Sample v+1 starts after the
            // sizes of samples 0..v have been added.
            off += uint64_t(le16(table + v * 2)) * 8;
            vagStart[size_t(v) + 1] = uint32_t(off);
        }
        if (off + uint64_t(le16(table + vs * 2)) * 8 > bodyLen + 8) { error = "Corpo VAG menor que a tabela de tamanhos"; return false; }
        ok = true;
        return true;
    }
    const Prog& prog(int program) const { return progs[size_t(std::clamp(program, 0, 127))]; }
    const Tone* toneFor(int program, int toneIndex) const {
        if (program < 0 || program > 127) return nullptr;
        const Prog& p = progs[size_t(program)];
        if (toneIndex < 0 || toneIndex >= p.tones || p.page >= ps) return nullptr;
        return &tones[size_t(p.page) * 16 + size_t(toneIndex)];
    }
};

// ---------------------------------------------------------------- SEQ score
struct SeqEvent {
    double time = 0;       // absolute seconds from the first event
    uint64_t tick = 0;     // absolute ticks
    uint8_t kind = 0;      // 0 note on, 1 note off, 2 control, 3 program, 4 bend, 5 end
    uint8_t ch = 0, d1 = 0, d2 = 0;
};

struct Seq {
    bool ok = false, truncated = false;
    S error;
    int ppqn = 480;
    uint32_t headerTempo = 500000;
    int events = 0, noteOns = 0, notes = 0, programs = 0, bends = 0, controls = 0, metaCount = 0;
    double duration = 0;
    bool hasLoop = false;
    double loopStart = 0, loopEnd = 0;
    std::vector<SeqEvent> list;

    static int readVlq(const uint8_t* d, size_t n, size_t& p) {
        int v = 0;
        for (int i = 0; i < 4 && p < n; ++i) {
            uint8_t b = d[p++];
            v = (v << 7) | (b & 0x7f);
            if (!(b & 0x80)) break;
        }
        return v;
    }

    bool parse(const uint8_t* d, size_t n) {
        ok = false; truncated = false; list.clear();
        events = noteOns = notes = programs = bends = controls = metaCount = 0;
        duration = 0; hasLoop = false; loopStart = loopEnd = 0;
        if (!d || n < 16 || std::memcmp(d, "pQES", 4) != 0) { error = "SEQ sem assinatura pQES"; return false; }
        const uint32_t version = be32(d + 4);
        size_t p;
        if (version == 1) { ppqn = int(be16(d + 8)); headerTempo = be24(d + 10); p = 15; }
        else if ((version >> 16) == 1) { ppqn = int(be16(d + 6)); headerTempo = be24(d + 8); p = 13; }
        else { error = "Formato antigo de SEQ"; return false; }
        if (ppqn <= 0 || ppqn > 0x8000) { error = "PPQN invalido"; return false; }
        if (headerTempo == 0) headerTempo = 500000;
        uint32_t tempo = headerTempo;
        uint64_t tick = 0;
        double time = 0;
        uint8_t running = 0;
        bool ended = false;
        while (p < n && !ended) {
            int delta = readVlq(d, n, p);
            tick += uint64_t(delta);
            time += double(delta) * double(tempo) / (double(ppqn) * 1e6);
            if (p >= n) { truncated = true; break; }
            uint8_t byte = d[p];
            uint8_t status;
            if (byte & 0x80) { status = byte; ++p; running = status; }
            else status = running;
            ++events;
            if (status == 0xff) {
                if (p >= n) { truncated = true; break; }
                uint8_t meta = d[p++];
                ++metaCount;
                if (meta == 0x2f) {
                    SeqEvent e; e.time = time; e.tick = tick; e.kind = 5;
                    list.push_back(e);
                    duration = time;
                    ended = true;
                    break;
                } else if (meta == 0x51) {
                    if (p + 3 > n) { truncated = true; break; }
                    tempo = be24(d + p); p += 3;
                    if (!tempo) tempo = 500000;
                } else { truncated = true; break; }
                // Retail latches 0xFF as running status after a meta event.
                running = 0xff;
                continue;
            }
            if (status >= 0xf0) { truncated = true; break; }
            uint8_t hi = status & 0xf0;
            SeqEvent e; e.time = time; e.tick = tick; e.ch = status & 15;
            if (hi == 0x80 || hi == 0x90 || hi == 0xa0 || hi == 0xb0 || hi == 0xe0) {
                if (p + 2 > n) { truncated = true; break; }
                e.d1 = d[p]; e.d2 = d[p + 1]; p += 2;
                if (hi == 0x90 && e.d2) { e.kind = 0; ++noteOns; }
                else if (hi == 0x80 || (hi == 0x90 && !e.d2)) { e.kind = 1; }
                else if (hi == 0xb0) {
                    e.kind = 2; ++controls;
                    if (e.d1 == 0x63 && e.d2 == 20) { if (!hasLoop) { hasLoop = true; loopStart = time; } }
                    if (e.d1 == 0x63 && e.d2 == 30) loopEnd = time;
                } else if (hi == 0xe0) { e.kind = 4; ++bends; }
                else e.kind = 6;
                if (e.kind != 6) list.push_back(e);
            } else if (hi == 0xc0) {
                if (p + 1 > n) { truncated = true; break; }
                e.kind = 3; e.d1 = d[p++]; ++programs;
                list.push_back(e);
            } else if (hi == 0xd0) {
                if (p + 1 > n) { truncated = true; break; }
                p += 1;
            } else { truncated = true; break; }
        }
        if (!ended) duration = time;
        ok = true;
        return true;
    }
};

// ---------------------------------------------------------------- synth math
inline uint16_t pitchTable(int idx) {
    idx = std::clamp(idx, 0, 191);
    return uint16_t(std::floor(4096.0 * std::exp2(double(idx) / 192.0)));
}
inline uint16_t pitchAtIndex(int key, int fine, const Vab::Tone& t) {
    int n = key + 60 - int(t.center);
    int q = n / 12, r = n % 12; // MIPS div truncates toward zero
    int idx = r * 16 + fine;
    if (idx < 0) { idx += 192; --q; }
    // Wrap octaves if the fine index ever crosses the table bound.
    while (idx >= 192) { idx -= 192; ++q; }
    idx = std::clamp(idx, 0, 191);
    uint32_t v = pitchTable(idx);
    int sh = q - 5;
    if (sh > 0) v = std::min<uint32_t>(v << std::min(sh, 8), 0x3fff);
    else if (sh < 0) v >>= std::min(-sh, 16);
    return uint16_t(std::min<uint32_t>(v, 0x3fff));
}
inline uint16_t sequencerPitch(int note, const Vab::Tone& t) {
    int fine = std::min(int(t.shift) >> 3, 15);
    return pitchAtIndex(note, fine, t);
}
inline uint16_t pitchFromKey(int key, int fine, const Vab::Tone& t) {
    int raw = (fine + int(t.shift)) >> 3;
    if (raw >= 16) return pitchAtIndex(key + 1, raw - 16, t);
    return pitchAtIndex(key, raw, t);
}
inline uint16_t bentPitch(int note, int wheel, const Vab::Tone& t) {
    int off = wheel - 0x40;
    int key = note, fine = 0;
    if (off > 0) {
        int v = off * int(t.pbmax);
        key += v / 0x3f;
        fine = (v % 0x3f) * 2;
    } else if (off < 0) {
        int v = off * int(t.pbmin);
        int whole = v / 0x40;
        key += whole - 1;
        fine = (v - whole * 0x40) * 2 + 0x7f;
    }
    return pitchFromKey(key, fine, t);
}
inline void panStage(int64_t& l, int64_t& r, int pan) {
    pan = std::clamp(pan, 0, 127);
    if (pan < 0x40) r = r * pan / 0x3f;
    else l = l * (0x7f - pan) / 0x3f;
}

// ---------------------------------------------------------------- player
struct Player {
    Spu spu;
    Vab vab;
    Seq seq;
    bool loaded = false, finished = false, ended = false;
    double now = 0;       // seconds rendered / current position
    double endHold = 0;   // seconds spent releasing tails after the end marker
    size_t next = 0;
    std::array<uint8_t, 16> chProg{}, chVol{}, chPan{};
    struct Active {
        int voice = -1, ch = 0, key = 0, prog = 0, tone = 0;
        int vel = 0;
    };
    std::vector<Active> active;
    std::array<uint64_t, 24> voiceStamp{};
    uint64_t stamp = 0;
    // Diagnostics for tests: voice key-on count and a per-note wind check.
    uint64_t keyOns = 0, droppedNotes = 0;

    bool load(const std::vector<uint8_t>& seqBytes, const std::vector<uint8_t>& vabBytes, S& error) {
        loaded = false;
        if (!seq.parse(seqBytes.data(), seqBytes.size())) { error = seq.error; return false; }
        if (!vab.parse(vabBytes)) { error = vab.error; return false; }
        spu.clearRegisters();
        std::memset(spu.audioRam, 0, sizeof spu.audioRam);
        const uint32_t base = 0x10000;
        if (vab.bodyOffset >= vab.data.size() ||
            size_t(base) + (vab.data.size() - vab.bodyOffset) > sizeof spu.audioRam) {
            error = "Banco VAB maior que a RAM de audio";
            return false;
        }
        std::memcpy(spu.audioRam + base, vab.data.data() + vab.bodyOffset, vab.data.size() - vab.bodyOffset);
        reset();
        loaded = true;
        return true;
    }
    void reset() {
        spu.clearRegisters();
        for (int c = 0; c < 16; ++c) { chProg[c] = 0; chVol[c] = 127; chPan[c] = 0x40; }
        active.clear();
        voiceStamp.fill(0);
        stamp = 0; next = 0; now = 0; finished = false; ended = false; endHold = 0;
        keyOns = 0; droppedNotes = 0;
    }

    int allocVoice() {
        for (int v = 0; v < 24; ++v) if (!spu.voices[v].stage) return v;
        int best = 0;
        for (int v = 1; v < 24; ++v) if (voiceStamp[v] < voiceStamp[best]) best = v;
        for (size_t i = 0; i < active.size(); ++i)
            if (active[i].voice == best) { active.erase(active.begin() + long(i)); break; }
        return best;
    }
    void keyOffVoice(int voice) {
        if (voice < 0 || voice >= 24) return;
        spu.key(0x18c + (voice >= 16 ? 2 : 0), 1u << (voice & 15));
    }
    void computeVolumes(int ch, int prog, const Vab::Tone& t, int vel, int64_t& l, int64_t& r) const {
        const Vab::Prog& pr = vab.prog(prog);
        int64_t effVel = int64_t(vel) * chVol[ch] / 127;
        int64_t head = effVel * vab.mvol * 0x3fff / 0x3f01;
        int64_t combined = head * pr.mvol * t.vol / 0x3f01;
        l = r = combined;
        panStage(l, r, t.pan); panStage(l, r, pr.mpan); panStage(l, r, chPan[ch]);
        l = l * l / 0x3fff; r = r * r / 0x3fff;
        l = std::clamp<int64_t>(l, 0, 0x3fff); r = std::clamp<int64_t>(r, 0, 0x3fff);
    }
    void keyOn(int voice, int ch, int prog, int toneIndex, int note, int vel, int wheel, bool bent) {
        const Vab::Tone* t = vab.toneFor(prog, toneIndex);
        if (!t || t->vag <= 0 || t->vag > vab.vs) { ++droppedNotes; return; }
        int64_t l = 0, r = 0;
        computeVolumes(ch, prog, *t, vel, l, r);
        const uint32_t addr = 0x10000 + vab.vagStart[size_t(t->vag)];
        const uint16_t pitch = bent ? bentPitch(note, wheel, *t) : sequencerPitch(note, *t);
        const int b = voice * 16;
        spu.setSoundReg(b + 0, uint16_t(l));
        spu.setSoundReg(b + 2, uint16_t(r));
        spu.setSoundReg(b + 4, pitch);
        spu.setSoundReg(b + 6, uint16_t(addr >> 3));
        spu.setSoundReg(b + 8, t->adsr1);
        spu.setSoundReg(b + 10, t->adsr2);
        spu.setSoundReg(b + 12, 0);
        spu.setSoundReg(b + 14, 0);
        spu.key(0x188 + (voice >= 16 ? 2 : 0), 1u << (voice & 15));
        voiceStamp[voice] = ++stamp;
        ++keyOns;
    }
    void noteOn(int ch, int key, int vel) {
        const int prog = chProg[ch];
        const Vab::Prog& pr = vab.prog(prog);
        if (pr.tones <= 0) return;
        noteOff(ch, key); // retrigger drops any prior instance of the same key
        bool any = false;
        for (int t = 0; t < pr.tones && t < 16; ++t) {
            const Vab::Tone* tone = vab.toneFor(prog, t);
            if (!tone || tone->vag <= 0) continue;
            if (key < tone->min || key > tone->max) continue;
            const int voice = allocVoice();
            keyOn(voice, ch, prog, t, key, vel, 0x40, false);
            if (!spu.voices[voice].stage) continue;
            Active a; a.voice = voice; a.ch = ch; a.key = key; a.prog = prog; a.tone = t; a.vel = vel;
            active.push_back(a);
            any = true;
        }
        (void)any;
    }
    void noteOff(int ch, int key) {
        for (size_t i = 0; i < active.size();) {
            Active& a = active[i];
            if (a.ch == ch && a.key == key) {
                keyOffVoice(a.voice);
                active.erase(active.begin() + long(i));
            } else ++i;
        }
    }
    void releaseAll() {
        for (auto& a : active) keyOffVoice(a.voice);
        active.clear();
    }
    void remixChannel(int ch) {
        for (auto& a : active) {
            if (a.ch != ch) continue;
            const Vab::Tone* t = vab.toneFor(a.prog, a.tone);
            if (!t) continue;
            int64_t l = 0, r = 0;
            computeVolumes(ch, a.prog, *t, a.vel, l, r);
            spu.setSoundReg(a.voice * 16 + 0, uint16_t(l));
            spu.setSoundReg(a.voice * 16 + 2, uint16_t(r));
        }
    }
    void bendChannel(int ch, int wheel) {
        for (auto& a : active) {
            if (a.ch != ch) continue;
            const Vab::Tone* t = vab.toneFor(a.prog, a.tone);
            if (!t) continue;
            spu.setSoundReg(a.voice * 16 + 4, bentPitch(a.key, wheel, *t));
        }
    }
    void fire(const SeqEvent& e) {
        switch (e.kind) {
        case 0: noteOn(e.ch, e.d1, e.d2); break;
        case 1: noteOff(e.ch, e.d1); break;
        case 2:
            if (e.d1 == 0x07 || e.d1 == 0x0b) { chVol[e.ch] = uint8_t(std::min<int>(e.d2, 127)); remixChannel(e.ch); }
            else if (e.d1 == 0x0a) { chPan[e.ch] = uint8_t(std::min<int>(e.d2, 127)); remixChannel(e.ch); }
            else if (e.d1 == 0x78 || e.d1 == 0x79 || e.d1 == 0x7b) {
                for (int k = 0; k < 128; ++k) noteOff(e.ch, k);
            }
            break;
        case 3: chProg[e.ch] = e.d1; break;
        case 4: bendChannel(e.ch, e.d2); break;
        case 5: finished = true; releaseAll(); break;
        default: break;
        }
    }
    // Append stereo frames. Returns frames written (output for the silent tail is zeroed).
    size_t mix(int16_t* out, size_t frames) {
        if (!loaded) { std::memset(out, 0, frames * 4); return 0; }
        size_t done = 0;
        int guard = 0;
        while (done < frames && guard++ < 200000) {
            if (ended) break;
            if (finished) {
                if (spu.activeVoices() == 0 || endHold > 4.0) { ended = true; break; }
                const size_t chunk = std::min<size_t>(frames - done, 1024);
                spu.mix(out + done * 2, U(chunk));
                done += chunk;
                const double dt = double(chunk) / 44100.0;
                now += dt; endHold += dt;
                continue;
            }
            while (next < seq.list.size() && seq.list[next].time <= now + 1e-9) {
                fire(seq.list[next]);
                ++next;
                if (finished) break;
            }
            if (finished) continue;
            if (next >= seq.list.size()) { finished = true; releaseAll(); continue; }
            size_t chunk = frames - done;
            const double dt = seq.list[next].time - now;
            if (dt > 0) {
                const size_t until = size_t(std::ceil(dt * 44100.0));
                if (until > 0 && until < chunk) chunk = until;
            }
            if (chunk == 0) continue;
            spu.mix(out + done * 2, U(chunk));
            done += chunk;
            now += double(chunk) / 44100.0;
        }
        if (done < frames) std::memset(out + done * 2, 0, (frames - done) * 4);
        return frames;
    }
    void seek(double target) {
        if (!loaded) return;
        target = std::clamp(target, 0.0, std::max(0.0, seq.duration));
        reset();
        struct Pending { int ch, prog, key, vel; };
        std::vector<Pending> pending;
        size_t i = 0;
        for (; i < seq.list.size() && seq.list[i].time < target; ++i) {
            const SeqEvent& e = seq.list[i];
            if (e.kind == 2) {
                if (e.d1 == 0x07 || e.d1 == 0x0b) chVol[e.ch] = uint8_t(std::min<int>(e.d2, 127));
                else if (e.d1 == 0x0a) chPan[e.ch] = uint8_t(std::min<int>(e.d2, 127));
                else if (e.d1 == 0x78 || e.d1 == 0x79 || e.d1 == 0x7b) pending.erase(
                    std::remove_if(pending.begin(), pending.end(), [&](const Pending& p) { return p.ch == e.ch; }), pending.end());
            } else if (e.kind == 3) chProg[e.ch] = e.d1;
            else if (e.kind == 0) {
                bool closed = false;
                for (size_t j = i + 1; j < seq.list.size(); ++j) {
                    const SeqEvent& o = seq.list[j];
                    if (o.time > target) break;
                    if (o.kind == 1 && o.ch == e.ch && o.d1 == e.d1) closed = true;
                    if (o.kind == 0 && o.ch == e.ch && o.d1 == e.d1) closed = true;
                }
                if (!closed) pending.push_back({e.ch, chProg[e.ch], e.d1, e.d2});
            }
        }
        for (auto& p : pending) {
            const Vab::Prog& pr = vab.prog(p.prog);
            for (int t = 0; t < pr.tones && t < 16; ++t) {
                const Vab::Tone* tone = vab.toneFor(p.prog, t);
                if (!tone || tone->vag <= 0 || p.key < tone->min || p.key > tone->max) continue;
                const int voice = allocVoice();
                keyOn(voice, p.ch, p.prog, t, p.key, p.vel, 0x40, false);
                if (spu.voices[voice].stage) {
                    Active a; a.voice = voice; a.ch = p.ch; a.key = p.key; a.prog = p.prog; a.tone = t; a.vel = p.vel;
                    active.push_back(a);
                }
            }
        }
        next = i;
        now = target;
        if (target >= seq.duration - 1e-6) { finished = true; }
    }
    double position() const { return std::min(now, seq.duration); }
};

// ---------------------------------------------------------------- library
struct TrackInfo {
    int id = 0, entry = 0, seqBlock = 0, noteOns = 0, programs = 0, vags = 0;
    int seqSize = 0, vabSize = 0;
    S title; // empty: the UI composes the localised placeholder and flags it pending
    std::vector<S> composers;
    double duration = 0, loopStart = 0, loopEnd = 0;
    bool hasLoop = false;
    S seqFile, vabFile, seqSha, vabSha, psfRef;
};

struct Library {
    bool ready = false;
    S error, dir;
    int containerEntries = 0, musicEntries = 0, sfxEntries = 0, duplicateEntries = 0, skippedEntries = 0;
    std::vector<TrackInfo> tracks;
    static constexpr const char* kSchema = "london-music-v1";
    static constexpr const char* kComposer1 = "Yukinori Kikuchi";
    static constexpr const char* kComposer2 = "Yuji Ogawa";
};

// Cross-reference between SOUND.PAC music entries and the public PSF set
// (Zophar's Domain, "London Seirei Tanteidan" PlayStation PSF), verified by
// matching each PSF's embedded SEQ bytes against the disc's SOUND.PAC.
inline S psfRefForEntry(int entry) {
    static const std::pair<int, int> refs[] = {
        {40, 1}, {41, 2}, {42, 3}, {43, 4}, {44, 5}, {45, 6}, {46, 7}, {47, 8}, {48, 9},
        {49, 10}, {50, 11}, {51, 12}, {52, 13}, {53, 14}, {54, 15}, {55, 16}, {56, 17},
        {57, 18}, {58, 19}, {59, 20}, {61, 21}, {63, 22}, {64, 23}, {65, 24}, {82, 25},
        {39, 26},
    };
    for (auto& [e, n] : refs) if (e == entry) return "Zophar PSF " + (n < 10 ? S("0") + std::to_string(n) : std::to_string(n));
    return S();
}
inline int psfNumberForEntry(int entry) {
    static const std::pair<int, int> refs[] = {
        {40, 1}, {41, 2}, {42, 3}, {43, 4}, {44, 5}, {45, 6}, {46, 7}, {47, 8}, {48, 9},
        {49, 10}, {50, 11}, {51, 12}, {52, 13}, {53, 14}, {54, 15}, {55, 16}, {56, 17},
        {57, 18}, {58, 19}, {59, 20}, {61, 21}, {63, 22}, {64, 23}, {65, 24}, {82, 25},
        {39, 26},
    };
    for (auto& [e, n] : refs) if (e == entry) return n;
    return 0;
}

// Fraction of the score's note-ons that resolve to a tone in the bank (tone
// page present and key range covering the note). Used to tell which VAB is
// the real partner when two containers share the same SEQ bytes.
inline double vabCoverage(const Vab& vab, const Seq& seq) {
    int progs[16]{};
    int total = 0, covered = 0;
    for (const auto& e : seq.list) {
        if (e.kind == 3) progs[e.ch] = e.d1;
        else if (e.kind == 0) {
            ++total;
            const Vab::Prog& pr = vab.prog(progs[e.ch]);
            for (int t = 0; t < pr.tones && t < 16; ++t) {
                const Vab::Tone* tone = vab.toneFor(progs[e.ch], t);
                if (tone && tone->vag > 0 && e.d1 >= tone->min && e.d1 <= tone->max) { ++covered; break; }
            }
        }
    }
    return total ? double(covered) / double(total) : 0.0;
}

struct PacEntry {
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> blocks; // id, bytes
};

// Parse SOUND.PAC into containers of blocks.
inline std::vector<PacEntry> parseSoundPac(const std::vector<uint8_t>& pac, S& error) {
    std::vector<PacEntry> out;
    if (pac.size() < 2048 || le32(pac.data()) != 83) { error = "SOUND.PAC sem cabecalho esperado"; return out; }
    const uint32_t count = le32(pac.data());
    const uint32_t total = le32(pac.data() + 4);
    if (size_t(8) + size_t(count) * 8 > 2048) { error = "Tabela SOUND.PAC truncada"; return out; }
    uint64_t sum = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t id = le32(pac.data() + 8 + i * 8);
        if (id != i) { error = "Indice SOUND.PAC fora de ordem"; return out; }
        sum += le32(pac.data() + 12 + i * 8);
    }
    if (sum != total || 2048 + sum != pac.size()) { error = "Tamanhos do SOUND.PAC inconsistentes"; return out; }
    uint64_t offset = 2048;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t size = le32(pac.data() + 12 + i * 8);
        if (offset + size > pac.size() || size < 16) { error = "Entrada SOUND.PAC invalida"; return out; }
        const uint8_t* p = pac.data() + offset;
        const uint32_t nblocks = le32(p);
        const uint32_t bodyTotal = le32(p + 4);
        if (nblocks < 2 || nblocks > 64 || size_t(8) + size_t(nblocks) * 8 > size) { error = "Blocos SOUND.PAC truncados"; return out; }
        size_t pos = 8 + size_t(nblocks) * 8;
        uint64_t acc = 0;
        PacEntry entry;
        for (uint32_t k = 0; k < nblocks; ++k) {
            const uint32_t bsz = le32(p + 12 + k * 8);
            if (pos + bsz > size) { error = "Bloco SOUND.PAC fora da entrada"; return out; }
            entry.blocks.emplace_back(le32(p + 8 + k * 8), std::vector<uint8_t>(p + pos, p + pos + bsz));
            pos += bsz;
            acc += bsz;
        }
        if (acc != bodyTotal) { error = "Soma dos blocos difere do total"; return out; }
        out.push_back(std::move(entry));
        offset += size;
    }
    return out;
}

inline json trackJson(const TrackInfo& t) {
    json j = {
        {"id", t.id}, {"entry", t.entry}, {"seq_block", t.seqBlock},
        {"seq", t.seqFile}, {"vab", t.vabFile},
        {"seq_bytes", t.seqSize}, {"vab_bytes", t.vabSize},
        {"seq_sha256", t.seqSha}, {"vab_sha256", t.vabSha},
        {"note_ons", t.noteOns}, {"programs", t.programs}, {"vags", t.vags},
        {"duration", t.duration}, {"has_loop", t.hasLoop},
        {"loop_start", t.loopStart}, {"loop_end", t.loopEnd},
        {"title", t.title}, {"title_status", t.title.empty() ? "unconfirmed" : "source_verified"},
        {"composer", t.composers}, {"composer_status", "game_credit_only"},
    };
    if (!t.psfRef.empty()) j["psf_ref"] = t.psfRef;
    return j;
}

// Build (or rebuild) the local music library from the player's disc image.
// Atomic: writes into a staging directory and swaps it in at the end.
inline bool buildLibrary(const fs::path& iso, const fs::path& discJson, const fs::path& outDir,
                         std::function<void(float, const char*)> progress, S& error) {
    fs::path staging;
    try {
        error.clear();
        auto report = [&](float f, const char* what) { if (progress) progress(f, what); };
        report(0.0f, "disc");
        std::error_code ec;
        if (!fs::is_regular_file(iso, ec)) throw std::runtime_error("Copia original (ISO) nao encontrada");
        if (!fs::is_regular_file(discJson, ec)) throw std::runtime_error("Indice do disco ausente");
        json doc = json::parse(readText(discJson, 8 << 20));
        const S discSha = doc.value("sha256", S());
        if (!doc.contains("files") || !doc["files"].contains("SOUND.PAC")) throw std::runtime_error("SOUND.PAC nao consta no indice do disco");
        const auto& item = doc["files"]["SOUND.PAC"];
        const uint64_t sector = item.at(0).get<uint64_t>();
        const uint64_t size = item.at(1).get<uint64_t>();
        if (size < 2048 || size > (64u << 20)) throw std::runtime_error("Tamanho de SOUND.PAC inesperado");
        const auto isoSize = fs::file_size(iso, ec);
        if (ec || isoSize < (sector * 2048 + size)) throw std::runtime_error("Imagem do disco incompleta");
        report(0.05f, "pac");
        std::vector<uint8_t> pac(static_cast<size_t>(size));
        {
            std::ifstream in(iso, std::ios::binary);
            in.seekg(std::streamoff(sector * 2048));
            if (!in.read((char*)pac.data(), std::streamsize(size))) throw std::runtime_error("Falha ao ler SOUND.PAC da copia original");
        }
        S parseError;
        auto entries = parseSoundPac(pac, parseError);
        if (entries.empty()) throw std::runtime_error(parseError.empty() ? S("SOUND.PAC vazio") : parseError);
        report(0.15f, "classify");

        struct Candidate {
            int entry = 0, seqBlock = 0, seqIndex = 0;
            double coverage = 0;
            Vab vab;
            Seq seq;
            std::vector<uint8_t> seqBytes, vabBytes;
        };
        std::vector<Candidate> music;
        int sfx = 0, dup = 0, skipped = 0;
        for (size_t idx = 0; idx < entries.size(); ++idx) {
            const auto& blocks = entries[idx].blocks;
            // First block: VAB header. Some block carries the VAG body (no pBAV/pQES magic).
            int vabBlock = -1, bodyBlock = -1;
            std::vector<int> seqBlocks;
            for (size_t k = 0; k < blocks.size(); ++k) {
                const auto& d = blocks[k].second;
                if (d.size() >= 4 && std::memcmp(d.data(), "pBAV", 4) == 0 && vabBlock < 0) vabBlock = int(k);
                else if (d.size() >= 4 && std::memcmp(d.data(), "pQES", 4) == 0) seqBlocks.push_back(int(k));
                else bodyBlock = int(k);
            }
            if (vabBlock < 0 || bodyBlock < 0) { ++skipped; continue; }
            std::vector<uint8_t> vabBytes = blocks[size_t(vabBlock)].second;
            const auto& body = blocks[size_t(bodyBlock)].second;
            vabBytes.insert(vabBytes.end(), body.begin(), body.end());
            Vab vab;
            bool vabOk = vab.parse(vabBytes);
            // Classify: music = a clean SEQ with at least 40 note-ons lasting 5 s or more.
            int bestBlock = -1, bestIndex = -1;
            Seq best;
            for (size_t s = 0; s < seqBlocks.size(); ++s) {
                const auto& d = blocks[size_t(seqBlocks[s])].second;
                Seq sq;
                sq.parse(d.data(), d.size());
                if (!sq.ok || sq.truncated) continue;
                if (sq.noteOns < 40 || sq.duration < 5.0) continue;
                if (bestBlock < 0 || sq.duration > best.duration) { bestBlock = seqBlocks[s]; bestIndex = int(s); best = std::move(sq); }
            }
            if (bestBlock < 0 || !vabOk) { ++sfx; continue; }
            const auto& seqBytes = blocks[size_t(bestBlock)].second;
            Candidate c;
            c.entry = int(idx); c.seqBlock = blocks[size_t(bestBlock)].first; c.seqIndex = bestIndex;
            c.coverage = vabCoverage(vab, best);
            c.vab = std::move(vab); c.seq = std::move(best);
            c.seqBytes = seqBytes; c.vabBytes = std::move(vabBytes);
            // Two containers can share the same score bytes (entry 60 and 82);
            // keep the one whose bank actually carries the score's programs.
            auto twin = std::find_if(music.begin(), music.end(), [&](const Candidate& m) { return m.seqBytes == seqBytes; });
            if (twin != music.end()) {
                ++dup;
                if (c.coverage > twin->coverage + 1e-9) *twin = std::move(c);
            } else music.push_back(std::move(c));
            report(0.15f + 0.25f * float(idx + 1) / float(entries.size()), "classify");
        }
        if (music.empty()) throw std::runtime_error("Nenhuma musica encontrada no SOUND.PAC");
        // Order: public PSF/gamerip order (01..26) first, then tracks without a
        // public counterpart (the prologue cue, SOUND.PAC entry 62) at the end.
        std::sort(music.begin(), music.end(), [](const Candidate& a, const Candidate& b) {
            int pa = psfNumberForEntry(a.entry), pb = psfNumberForEntry(b.entry);
            if (!pa) pa = 1000;
            if (!pb) pb = 1000;
            if (pa != pb) return pa < pb;
            return a.entry < b.entry;
        });

        report(0.42f, "write");
        staging = outDir;
        staging += ".building";
        fs::remove_all(staging, ec);
        fs::create_directories(staging / "banks", ec);
        if (!fs::is_directory(staging / "banks")) throw std::runtime_error("Nao foi possivel criar a pasta da biblioteca");
        Library lib;
        lib.containerEntries = int(entries.size());
        lib.sfxEntries = sfx; lib.duplicateEntries = dup; lib.skippedEntries = skipped;
        json tracks = json::array();
        int id = 0;
        for (const auto& c : music) {
            TrackInfo t;
            t.id = ++id; t.entry = c.entry; t.seqBlock = c.seqBlock;
            t.noteOns = c.seq.noteOns; t.programs = c.vab.ps; t.vags = c.vab.vs;
            t.seqSize = int(c.seqBytes.size()); t.vabSize = int(c.vabBytes.size());
            t.duration = c.seq.duration; t.hasLoop = c.seq.hasLoop;
            t.loopStart = c.seq.loopStart; t.loopEnd = c.seq.loopEnd;
            t.composers = {Library::kComposer1, Library::kComposer2};
            t.psfRef = psfRefForEntry(c.entry);
            const S base = "banks/" + std::to_string(c.entry);
            t.seqFile = base + ".seq"; t.vabFile = base + ".vab";
            writeBytes(staging / u8p(t.seqFile), c.seqBytes.data(), c.seqBytes.size());
            writeBytes(staging / u8p(t.vabFile), c.vabBytes.data(), c.vabBytes.size());
            t.seqSha = sha256Hex(c.seqBytes); t.vabSha = sha256Hex(c.vabBytes);
            tracks.push_back(trackJson(t));
            lib.tracks.push_back(t);
            report(0.42f + 0.50f * float(id) / float(music.size()), "write");
        }
        json manifest = {
            {"schema", Library::kSchema},
            {"source", {{"file", "SOUND.PAC"}, {"disc_sha256", discSha}, {"containers", int(entries.size())},
                        {"formats", "PsyQ libsnd: VAB (pBAV) banks + SEQ (pQES) scores + SPU-ADPCM VAG bodies"}}},
            {"counts", {{"music", id}, {"sfx_entries", sfx}, {"duplicate_entries", dup}, {"skipped_entries", skipped}}},
            {"credits", {{"music", {Library::kComposer1, Library::kComposer2}},
                         {"music_source", "Creditos finais do jogo (script S/19.): 音楽 菊池幸範, 小川祐司; conferido em VGMdb release 30236"},
                         {"per_track", "unconfirmed"}}},
            {"titles", {{"status", "unconfirmed"}, {"note", "Os creditos finais e as fontes publicas nao trazem nomes de faixa; usei a ordem dos bancos de SOUND.PAC."}}},
            {"player", {{"clock", "exact tempo from SEQ header/meta events"}, {"pass", "one full pass (intro + loop body) per playlist entry"}}},
            {"tracks", tracks},
        };
        const S text = manifest.dump(2);
        writeBytes(staging / "manifest.json", text.data(), text.size());
        report(0.94f, "swap");
        // Swap staging in. Keep an existing complete library if the swap fails.
        fs::remove_all(outDir, ec);
        fs::rename(staging, outDir, ec);
        if (ec) throw std::runtime_error("Nao foi possivel publicar a biblioteca: " + ec.message());
        lib.ready = true;
        lib.musicEntries = id;
        report(1.0f, "done");
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        std::error_code ec;
        if (!staging.empty()) fs::remove_all(staging, ec);
        return false;
    }
}

// Load and verify an existing library. Missing, unreadable or modified files
// leave `ready == false` so the caller can rebuild (incomplete cache recovery).
inline Library loadLibrary(const fs::path& dir) {
    Library lib;
    lib.dir = utf(dir);
    try {
        std::error_code ec;
        const auto manifestPath = dir / "manifest.json";
        if (!fs::is_regular_file(manifestPath, ec)) { lib.error = "Biblioteca de musicas ainda nao extraida"; return lib; }
        json doc = json::parse(readText(manifestPath, 4 << 20));
        if (doc.value("schema", S()) != Library::kSchema) { lib.error = "Biblioteca de musicas em versao desconhecida"; return lib; }
        lib.containerEntries = doc.value("source", json::object()).value("containers", 0);
        const auto& counts = doc.at("counts");
        lib.musicEntries = counts.value("music", 0);
        lib.sfxEntries = counts.value("sfx_entries", 0);
        lib.duplicateEntries = counts.value("duplicate_entries", 0);
        lib.skippedEntries = counts.value("skipped_entries", 0);
        for (const auto& jt : doc.at("tracks")) {
            TrackInfo t;
            t.id = jt.at("id").get<int>(); t.entry = jt.at("entry").get<int>(); t.seqBlock = jt.at("seq_block").get<int>();
            t.seqFile = jt.at("seq").get<S>(); t.vabFile = jt.at("vab").get<S>();
            t.seqSize = jt.at("seq_bytes").get<int>(); t.vabSize = jt.at("vab_bytes").get<int>();
            t.seqSha = jt.at("seq_sha256").get<S>(); t.vabSha = jt.at("vab_sha256").get<S>();
            t.noteOns = jt.value("note_ons", 0); t.programs = jt.value("programs", 0); t.vags = jt.value("vags", 0);
            t.duration = jt.at("duration").get<double>();
            t.hasLoop = jt.value("has_loop", false);
            t.loopStart = jt.value("loop_start", 0.0); t.loopEnd = jt.value("loop_end", 0.0);
            t.title = jt.value("title", S());
            t.composers = jt.value("composer", std::vector<S>{});
            t.psfRef = jt.value("psf_ref", S());
            if (t.seqFile.find("..") != S::npos || t.vabFile.find("..") != S::npos) throw std::runtime_error("Caminho invalido no manifesto");
            auto checkFile = [&](const S& rel, int expectSize, const S& expectSha) {
                const fs::path p = dir / u8p(rel);
                if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) != uint64_t(expectSize)) return false;
                auto bytes = readBytes(p, 4 << 20);
                return sha256Hex(bytes) == expectSha;
            };
            if (!checkFile(t.seqFile, t.seqSize, t.seqSha) || !checkFile(t.vabFile, t.vabSize, t.vabSha)) {
                lib.error = "Biblioteca de musicas incompleta; sera refeita";
                lib.tracks.clear();
                return lib;
            }
            lib.tracks.push_back(std::move(t));
        }
        if (lib.tracks.empty()) { lib.error = "Biblioteca de musicas vazia"; return lib; }
        lib.ready = true;
        lib.error.clear();
    } catch (const std::exception& e) {
        lib.ready = false;
        lib.tracks.clear();
        lib.error = e.what();
    }
    return lib;
}

// Read one track's raw assets from a ready library.
inline bool loadTrackFiles(const fs::path& dir, const TrackInfo& t, std::vector<uint8_t>& seqBytes, std::vector<uint8_t>& vabBytes, S& error) {
    try {
        seqBytes = readBytes(dir / u8p(t.seqFile), 4 << 20);
        vabBytes = readBytes(dir / u8p(t.vabFile), 4 << 20);
        if (sha256Hex(seqBytes) != t.seqSha || sha256Hex(vabBytes) != t.vabSha) { error = "Arquivo de musica corrompido"; return false; }
        return true;
    } catch (const std::exception& e) { error = e.what(); return false; }
}

// ---------------------------------------------------------------- export
// The disc contains no finished music files: every track is a SEQ score + VAB
// bank that the SPU renders. "Downloading" a track therefore renders it
// offline through the same Player/mixer as the launcher and writes a
// standard 16-bit stereo 44.1 kHz WAV (lossless at the source rate) with
// RIFF INFO tags. Nothing here needs an encoder library or the network.
struct WavMeta {
    S title, artist, album, comment, copyright, software, track;
};

// Render one track to the end (intro + loop body + release tail), exactly as
// the player hears it. Trailing all-zero frames are trimmed so the file ends
// where the sound does. `progress` receives 0..1; `cancelled` stops early.
inline bool renderTrack(const std::vector<uint8_t>& seqBytes, const std::vector<uint8_t>& vabBytes,
                        std::vector<int16_t>& pcm, double& scoreDuration, S& error,
                        const std::function<void(double)>& progress = {},
                        const std::function<bool()>& cancelled = {}) {
    error.clear();
    pcm.clear();
    scoreDuration = 0;
    Player p;
    if (!p.load(seqBytes, vabBytes, error)) return false;
    scoreDuration = p.seq.duration;
    std::array<int16_t, 735 * 2> block{};
    const double span = std::max(0.1, p.seq.duration);
    size_t guard = 0;
    while (!p.ended) {
        if (++guard > 400000) { error = "Renderizacao longa demais"; return false; }
        if (cancelled && cancelled()) { error = "Exportacao cancelada"; return false; }
        p.mix(block.data(), 735);
        pcm.insert(pcm.end(), block.begin(), block.end());
        if (progress) progress(std::min(1.0, std::max(0.0, p.now / span)));
    }
    size_t frames = pcm.size() / 2;
    while (frames > 0 && pcm[frames * 2 - 2] == 0 && pcm[frames * 2 - 1] == 0) --frames;
    if (frames == 0) { error = "Renderizacao vazia"; return false; }
    pcm.resize(frames * 2);
    if (progress) progress(1.0);
    return true;
}

inline void wavPut16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(uint8_t(v));
    b.push_back(uint8_t(v >> 8));
}
inline void wavPut32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
inline void wavPutTag(std::vector<uint8_t>& b, const char* id, const S& text) {
    if (text.empty()) return;
    b.insert(b.end(), id, id + 4);
    const uint32_t n = uint32_t(text.size() + 1); // NUL-terminated per INFO convention
    wavPut32(b, n);
    b.insert(b.end(), text.begin(), text.end());
    b.push_back(0);
    if (n & 1) b.push_back(0);
}

// Standard RIFF/WAVE PCM file: fmt (PCM, stereo, 16-bit), LIST INFO metadata
// and the raw stereo samples (little-endian, matching the host build).
inline std::vector<uint8_t> wavBytes(const std::vector<int16_t>& pcm, int rate, const WavMeta& meta) {
    if (pcm.size() % 2) throw std::runtime_error("PCM estereo invalido");
    const uint64_t frames = pcm.size() / 2;
    const uint64_t dataBytes = frames * 4;
    if (dataBytes > 0xFFFF0000ull) throw std::runtime_error("Audio grande demais para WAV");
    std::vector<uint8_t> info;
    info.insert(info.end(), {'I', 'N', 'F', 'O'});
    wavPutTag(info, "INAM", meta.title);
    wavPutTag(info, "IART", meta.artist);
    wavPutTag(info, "IPRD", meta.album);
    wavPutTag(info, "ITRK", meta.track);
    wavPutTag(info, "ICMT", meta.comment);
    wavPutTag(info, "ICOP", meta.copyright);
    wavPutTag(info, "ISFT", meta.software);
    if (info.size() & 1) info.push_back(0);
    const uint64_t riffSize = 4 + (8 + 16) + (8 + info.size()) + (8 + dataBytes + (dataBytes & 1));
    if (riffSize > 0xFFFFFFFFull) throw std::runtime_error("WAV grande demais");
    std::vector<uint8_t> out;
    out.reserve(size_t(riffSize) + 8);
    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    wavPut32(out, uint32_t(riffSize));
    out.insert(out.end(), {'W', 'A', 'V', 'E'});
    out.insert(out.end(), {'f', 'm', 't', ' '});
    wavPut32(out, 16);
    wavPut16(out, 1);                 // PCM
    wavPut16(out, 2);                 // stereo
    wavPut32(out, uint32_t(rate));
    wavPut32(out, uint32_t(rate) * 4); // byte rate
    wavPut16(out, 4);                 // block align
    wavPut16(out, 16);                // bits per sample
    out.insert(out.end(), {'L', 'I', 'S', 'T'});
    wavPut32(out, uint32_t(info.size()));
    out.insert(out.end(), info.begin(), info.end());
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    wavPut32(out, uint32_t(dataBytes));
    const size_t base = out.size();
    out.resize(base + size_t(dataBytes));
    if (dataBytes) std::memcpy(out.data() + base, pcm.data(), size_t(dataBytes));
    if (dataBytes & 1) out.push_back(0);
    return out;
}

} // namespace lmusic
