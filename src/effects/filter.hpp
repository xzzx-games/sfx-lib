#pragma once

#include <cmath>
#include <algorithm>

// Simple 2-pole resonant low-pass filter
// Based on the classic Moog ladder filter design
struct Filter {
    float cutoff = 20000.0f;  // Cutoff frequency in Hz
    float resonance = 0.0f;    // Resonance (0.0 - 1.0)
    bool enabled = false;

    // Filter state
    float z1 = 0.0f;
    float z2 = 0.0f;

    // Computed coefficients
    // Note: a0 stores the normalized b0 coefficient
    float a0 = 1.0f;  // Actually b0 (numerator)
    float a1 = 0.0f;  // Denominator coefficient
    float a2 = 0.0f;  // Denominator coefficient
    float b1 = 0.0f;  // Numerator coefficient
    float b2 = 0.0f;  // Numerator coefficient

    void init(float sampleRate) {
        updateCoefficients(sampleRate);
    }

    void updateCoefficients(float sampleRate) {
        if (!enabled) return;

        // Clamp cutoff to valid range
        float fc = std::clamp(cutoff, 20.0f, sampleRate * 0.48f);
        float res = std::clamp(resonance, 0.0f, 0.99f);

        // Calculate filter coefficients using bilinear transform
        float w0 = 2.0f * 3.14159265359f * fc / sampleRate;
        float cosw0 = std::cos(w0);
        float sinw0 = std::sin(w0);

        // Q is inversely related to resonance
        // Higher resonance = higher Q = more peaked response
        float Q = 1.0f / (1.0f - res * 0.95f);
        float alpha = sinw0 / (2.0f * Q);

        // Low-pass filter coefficients (standard biquad)
        // H(z) = (b0 + b1*z^-1 + b2*z^-2) / (a0 + a1*z^-1 + a2*z^-2)
        float b0 = (1.0f - cosw0) / 2.0f;
        b1 = 1.0f - cosw0;
        b2 = (1.0f - cosw0) / 2.0f;
        a0 = 1.0f + alpha;
        a1 = -2.0f * cosw0;
        a2 = 1.0f - alpha;

        // Normalize by a0
        b1 /= a0;
        b2 /= a0;
        a1 /= a0;
        a2 /= a0;
        this->a0 = b0 / a0;  // Store normalized b0 in a0 slot
    }

    float process(float input, float sampleRate) {
        if (!enabled) return input;

        // Biquad filter implementation (Direct Form II Transposed)
        // Using a0 to store b0 coefficient
        float output = a0 * input + z1;
        z1 = b1 * input - a1 * output + z2;
        z2 = b2 * input - a2 * output;

        return output;
    }

    void reset() {
        z1 = 0.0f;
        z2 = 0.0f;
    }
};
