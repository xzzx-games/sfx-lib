#pragma once

#include "util/lfsr.hpp"
#include "util/wavetype.hpp"
#include <algorithm>
#include <cmath>
#include <fileloader.hpp>

constexpr double TWO_PI = 6.28318530717958647692;

inline double wave_from_phase(WaveType type, double phase, double duty = 0.5) {
    switch(type) {
        case W_SQUARE: return (phase < duty) ? 1.0 : -1.0;
        case W_SINE:   return std::sin(phase * TWO_PI);
        case W_TRIANGLE:
            return (phase < 0.5) ? (phase * 4.0 - 1.0) : (3.0 - phase * 4.0);
        case W_SAW_ASC: return phase * 2.0 - 1.0;
        case W_SAW_DESC: return 1.0 - 2.0 * phase;
        default: return 0.0;
    }
}

struct Osc {
    WaveType type;
    double phase;
    double duty;
    LFSR lfsr;
    float heldNoise = 0.0f;
    // Wavetable fields
    WavData wav;
    float baseFreq = 0.0;
    bool useLerp = true;

    Osc(WaveType t=W_SQUARE, uint32_t seed = 12345)
        : type(t), phase(0.0), duty(0.5), lfsr(seed) {}

    Osc(WavData wav, WaveType t = W_WAVETABLE)
        : type(t), wav(wav) {}

    double tick_and_get(double rateHz, double sampleRate) {
        if(type == W_NOISE) {
            phase += rateHz / sampleRate;
            if(phase >= 1.0) {
                phase -= std::floor(phase);
                heldNoise = lfsr.next();
            }
            return heldNoise;
        } else if (type == W_WAVETABLE || type == W_CUSTOM) {
            auto& table = wav.samples;
            if (table.empty()) return 0.0;
            float safeBase = (baseFreq <= 0.0f) ? static_cast<float>(rateHz == 0.0 ? 1.0 : rateHz) : baseFreq;
            float pitchRatio = static_cast<float>(rateHz) / safeBase;
            phase += (double)wav.sampleRate / sampleRate * pitchRatio;
            int tableSize = static_cast<int>(table.size());
            if (tableSize <= 0) return 0.0;

            if (wav.loopStart >= 0 && wav.loopStart < tableSize) {
                int loopStart = std::clamp(wav.loopStart, 0, tableSize - 1);
                int loopEnd = wav.loopEnd > loopStart && wav.loopEnd <= tableSize ? wav.loopEnd : tableSize;
                double loopLength = static_cast<double>(loopEnd - loopStart);
                if (loopLength <= 0.0) {
                    loopLength = static_cast<double>(tableSize - loopStart);
                }
                if (loopLength <= 0.0) {
                    loopLength = static_cast<double>(tableSize);
                }

                if (phase >= loopEnd) {
                    phase = loopStart + std::fmod(phase - loopStart, loopLength);
                } else if (phase < loopStart) {
                    phase = loopStart + std::fmod(loopLength + std::fmod(phase - loopStart, loopLength), loopLength);
                }
            } else {
                if (phase >= tableSize) {
                    phase = std::fmod(phase, tableSize);
                }
            }

            int idx = (int)phase;

            if (!useLerp) {
                return table[idx];
            }
            
            int idxNext = (idx + 1) % table.size();
            float frac = (float)(phase - idx);

            return (1.0f - frac) * table[idx] + frac * table[idxNext];
        } else {
            phase += rateHz / sampleRate;
            if(phase >= 1.0) phase -= std::floor(phase);
            return wave_from_phase(type, phase, duty);
        }
    }
};
