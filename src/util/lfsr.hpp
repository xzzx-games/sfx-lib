#pragma once

#include <cstdint>

struct LFSR {
    uint32_t reg;
    uint32_t taps;
    uint32_t width;
    
    LFSR(uint32_t seed=1, uint32_t taps=0xB400, uint32_t width=16) 
        : reg(seed), taps(taps), width(width) {
        if (reg == 0) reg = 1; // avoid lockup
    }

    float next() {
        // Output bit: LSB
        uint32_t out = reg & 1;
        // XOR taps
        uint32_t fb = 0;
        uint32_t r = reg & taps;
        // parity (xor reduce)
        for (; r; r >>= 1) fb ^= (r & 1);
        // Shift and feed back
        reg >>= 1;
        reg |= (fb << (width - 1));
        // Mask to width to prevent lockup
        uint32_t mask = (width >= 31) ? 0x7FFFFFFF : ((1u << width) - 1);
        reg &= mask;
        return out ? 1.0f : -1.0f;
    }
};