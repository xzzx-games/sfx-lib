#pragma once

#include <vector>
#include <cstdint>
#include "oscillator.hpp"
#include "modsource.hpp"
#include "echo.hpp"
#include "filter.hpp"
#include <memory>
#include <cstdlib>
#include <algorithm>
#include <map>
#include <optional>

typedef std::pair<std::shared_ptr<ModSource>, ModTarget> Modulator;

struct Voice {
    Osc baseOsc;
    double baseFreq;
    double baseAmp;
    double baseDuty;
    float baseFilterCutoff = 20000.0f;
    float baseFilterRes = 0.0f;
    std::map<std::string, Modulator> modSources;
    std::optional<Echo> echo;
    std::optional<Filter> filter;
    double wavetableRootFreq = 0.0;
    bool gate = false;

    Voice(WaveType baseType=W_TRIANGLE, double freqHz=220.0, double amp=0.3)
        : baseOsc(baseType), baseFreq(freqHz), baseAmp(amp), baseDuty(0.5), gate(false) {}

    void setWaveType(WaveType type) {
        baseOsc.type = type;
        if (type != W_WAVETABLE && type != W_CUSTOM) {
            wavetableRootFreq = 0.0;
            baseOsc.wav.samples.clear();
            baseOsc.phase = 0.0;
        }
        // Initialize noise generator if switching to noise
        if (type == W_NOISE && baseOsc.heldNoise == 0.0f) {
            baseOsc.heldNoise = baseOsc.lfsr.next();
        }
    }

    void setWavetable(const WavData& wav, WaveType type, double rootFreq) {
        baseOsc.type = type;
        baseOsc.wav = wav;
        baseOsc.phase = 0.0;
        wavetableRootFreq = rootFreq > 0.0 ? rootFreq : baseFreq;
        baseOsc.baseFreq = wavetableRootFreq;
    }

    void setNoiseConfig(uint32_t seed, uint32_t taps, uint32_t width) {
        width = std::clamp(width, 2u, 31u);
        uint32_t mask = (width >= 31u) ? 0x7FFFFFFFu : ((1u << width) - 1u);
        seed &= mask;
        taps &= mask;
        if (seed == 0) seed = 1u;
        if (taps == 0) taps = 1u;
        baseOsc.lfsr.width = width;
        baseOsc.lfsr.taps = taps;
        baseOsc.lfsr.reg = seed;
        // Initialize heldNoise so the first sample isn't silent
        baseOsc.heldNoise = baseOsc.lfsr.next();
    }

    void addModSource(std::string id, std::shared_ptr<ModSource> modSource, ModTarget tgt = MOD_FREQ) {
        modSources[id] = {modSource, tgt};
    }

    void removeModSource(std::string id) {
        modSources.erase(id);
    }

    void addEcho(Echo echo) {
        this->echo = echo;
    }

    void removeEcho() {
        this->echo.reset();
    }

    void addFilter(Filter filt) {
        this->filter = filt;
    }

    void removeFilter() {
        this->filter.reset();
    }

    void init(double sampleRate) {
        baseOsc.phase = 0.0;
        if (wavetableRootFreq <= 0.0) {
            baseOsc.baseFreq = baseFreq;
        }
        gate = false;
        for(auto p : modSources) p.second.first->init(sampleRate);
    }

    void noteOn(double freq) {
        baseFreq = freq;
        if (baseOsc.type == W_WAVETABLE || baseOsc.type == W_CUSTOM) {
            baseOsc.phase = 0.0;
            if (wavetableRootFreq <= 0.0) {
                wavetableRootFreq = freq;
                baseOsc.baseFreq = wavetableRootFreq;
            }
        }
        gate = true;
        for (auto m : modSources) m.second.first->noteOn();
    }

    void noteOff() {
        gate = false;
        for (auto m : modSources) m.second.first->noteOff();
    }

    double process(double sampleRate) {
        if (!gate) {
            return 0.0;
        }
        double freq = baseFreq;
        double duty = baseDuty;
        double amp  = baseAmp;
        float filterCutoff = baseFilterCutoff;
        float filterRes = baseFilterRes;

        for(auto &p : modSources) {
            auto l = p.second.first;
            double mod = l->process();
            switch(p.second.second) {
                case MOD_FREQ: freq += mod; break;
                case MOD_DUTY: duty += mod; break;
                case MOD_AMP:  amp  *= std::max(mod, 0.0); break;
                case MOD_FILTER_CUTOFF: filterCutoff += static_cast<float>(mod); break;
                case MOD_FILTER_RES: filterRes += static_cast<float>(mod); break;
                default: break;
            }
        }

        if(freq < 1.0) freq = 1.0;
        baseOsc.duty = std::clamp(duty, 0.01, 0.99);
        amp = std::max(0.0, amp);

        double sample = baseOsc.tick_and_get(freq, sampleRate);

        if (filter.has_value()) {
            filter->cutoff = std::clamp(filterCutoff, 20.0f, static_cast<float>(sampleRate * 0.48));
            filter->resonance = std::clamp(filterRes, 0.0f, 0.99f);
            filter->updateCoefficients(static_cast<float>(sampleRate));
            sample = filter->process(static_cast<float>(sample), static_cast<float>(sampleRate));
        }

        if (echo.has_value()) {
            sample = echo->process(sample);
        }

        return sample * amp;
    }
};
