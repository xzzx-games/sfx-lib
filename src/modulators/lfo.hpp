#pragma once

#include "modsource.hpp"
#include "oscillator.hpp"
#include <algorithm>

struct LFO : public ModSource {
    Osc osc;
    double baseRate;
    double baseDepth;
    double baseDuty;
    double sampleRate;
    bool bipolar;
    bool sampleAndHold;
    // Duration in seconds before we resample
    double shRate = 0.0;
    int shCounter = 0;
    double heldValue = 0.0;
    int i = 0;

    LFO(WaveType t=W_TRIANGLE, double r=1.0, double d=1.0, bool bp = true, bool sh=false, double shRate=0.10, double duty=0.5)
        : osc(t),
            baseRate(r), baseDepth(d), baseDuty(duty), sampleRate(44100.0),
            bipolar(bp), sampleAndHold(sh), shRate(shRate) {
        setDuty(duty);
    }

    std::map<std::string, Modulator> modSources;
    std::optional<Echo> echo;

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

    void init(double sampleRate) {
        this->sampleRate = sampleRate;
        for(auto p : modSources) p.second.first->init(sampleRate);
    }

    void setDuty(double duty) {
        baseDuty = std::clamp(duty, 0.05, 0.95);
        if (osc.type == W_SQUARE) {
            osc.duty = baseDuty;
        }
    }

    double process() {
        double rate = baseRate;
        double depth = baseDepth;
        double rateOffset = 0.0;
        double depthOffset = 0.0;

        for(auto &p : modSources) {
            auto l = p.second.first;
            double mod = l->process();
            switch(p.second.second) {
                case MOD_RATE:
                    rateOffset += mod;
                    break;
                case MOD_DEPTH:
                    depthOffset += mod;
                    break;
            }
        }

        rate = std::max(0.0001, rate + rateOffset);
        depth = std::max(0.0, depth + depthOffset);

        double current = osc.tick_and_get(rate, sampleRate);
        if (!bipolar) {
            current = (current + 1.0) * 0.5;
        }

        double out;

        if(sampleAndHold) {
            if(++shCounter >= (sampleRate * shRate)) {
                shCounter = 0;
                heldValue = current;
            }
            out = heldValue * depth;
        } else {
            out = current * depth;
        }

        if (echo.has_value()) {
            out = echo->process(out);
        }

        return out;
    }
};
