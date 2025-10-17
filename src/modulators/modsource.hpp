#pragma once

struct ModSource {
    virtual double process() = 0;
    virtual void init(double sampleRate) = 0;
    virtual void noteOn(){};
    virtual void noteOff(){};
};

enum ModTarget {
    MOD_FREQ,
    MOD_DUTY,
    MOD_AMP,
    MOD_ECHO_DELAY,
    MOD_ECHO_DECAY,
    MOD_ECHO_MIX,
    MOD_DEPTH,
    MOD_RATE,
    MOD_FILTER_CUTOFF,
    MOD_FILTER_RES
};