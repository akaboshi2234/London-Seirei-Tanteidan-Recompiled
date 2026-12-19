#pragma once
#include <cstdint>
#include <bit>

#if defined(_WIN32)
#define EXPORT extern "C" __declspec(dllexport)
#else
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

struct State {
    uint32_t r[32], hi, lo, pc;
};

inline bool store16(uint8_t* ram, uint32_t addr, uint32_t value) {
    const auto segment = addr >> 29;
    if ((segment != 0 && segment != 4 && segment != 5) ||
        (addr & 0x1fffffffU) >= 0x800000 || (addr & 1)) return false;
    const auto index = addr & 0x1fffff;
    ram[index] = static_cast<uint8_t>(value);
    ram[index+1] = static_cast<uint8_t>(value >> 8);
    return true;
}
