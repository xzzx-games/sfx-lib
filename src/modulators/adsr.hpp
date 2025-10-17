#pragma once

#include "modsource.hpp"

struct ADSR : public ModSource {
    enum State { IDLE, ATTACK, DECAY, SUSTAIN, RELEASE };
    State state = IDLE;

    double attack = 0.0;
    double decay = 0.0;
    double sustain = 0.0;
    double release = 0.0;

    double value = 0.0;
    double sampleRate = 44100.0;
    double amount = 1.0;

    ADSR(float a = 0.0, float d = 0.0, float s = 0.0, float r = 0.0, float amt = 1.0f) {
        this->attack = a;
        this->decay = d;
        this->sustain = s;
        this->release = r;
        this->amount = amt;
    }

    void init(double sr) { sampleRate = sr; reset(); }
    void reset() { state = IDLE; value = 0.0; }

    void noteOn() { state = ATTACK; value = 0.0; }
    void noteOff() { state = RELEASE; }

    void setAmount(double amt) { amount = amt; }

    double process() {
        switch (state) {
            case IDLE: return 0.0;

            case ATTACK: {
                double step = 1.0 / (attack * sampleRate);
                value += step;
                if (value >= 1.0) { value = 1.0; state = DECAY; }
                break;
            }

            case DECAY: {
                double step = (1.0 - sustain) / (decay * sampleRate);
                value -= step;
                if (value <= sustain) { value = sustain; state = SUSTAIN; }
                break;
            }

            case SUSTAIN:
                break;

            case RELEASE: {
                double step = sustain / (release * sampleRate);
                value -= step;
                if (value <= 0.0) { value = 0.0; state = IDLE; }
                break;
            }
        }
        return value * amount;
    }
};
