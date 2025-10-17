#pragma once
#include <vector>
#include <algorithm>
#include <cmath>

struct Echo {
    // Config
    float size = 0;            // buffer duration in seconds
    float delay = 0;           // delay before first echo
    int repetitions = 3;
    float decay = 0.5f;
    bool cutoffSource = false;

    // Buffer
    std::vector<float> buffer;
    int writePos = 0;

    // State
    int sampleRate = 44100;
    int count = 0;             // global sample counter
    int playbackPos = 0;       // index for playback
    int echoesDone = 0;
    bool recording = true;
    bool active = false;

    void init(float sizeSec, float delaySec, float decayFactor, int reps, bool cutoff, int sr = 44100) {
        sampleRate = sr;
        int bufferSize = std::max(1, int(sizeSec * sampleRate));
        buffer.assign(bufferSize, 0.0f);

        size = sizeSec;
        delay = delaySec;
        decay = decayFactor;
        repetitions = reps;
        cutoffSource = cutoff;

        writePos = 0;
        playbackPos = 0;
        count = 0;
        echoesDone = 0;
        recording = true;
        active = false;
    }

    double process(double inputSample) {
        count++;
        if (cutoffSource) {
            if (!active) {
                if (count >= int(delay * sampleRate)) {
                    active = true;
                    recording = true;
                    writePos = 0;
                } else {
                    return inputSample;
                }
            }

            if (recording) {
                buffer[writePos++] = inputSample;
                if (writePos >= (int)buffer.size()) {
                    writePos = 0;
                    recording = false;
                    playbackPos = 0;
                    echoesDone = 0;
                }
                return inputSample;
            } else {
                if (echoesDone >= repetitions) return 0.0;

                // fractional playback position
                double pos = playbackPos;
                int i0 = int(pos) % buffer.size();
                int i1 = (i0 + 1) % buffer.size();
                double frac = pos - floor(pos);

                // lerp between consecutive samples
                double out = (1.0 - frac) * buffer[i0] + frac * buffer[i1];

                // apply decay per repetition
                out *= std::pow(decay, echoesDone + 1);

                // advance playback position (can be fractional)
                playbackPos += 1.0;
                if (playbackPos >= buffer.size()) {
                    playbackPos -= buffer.size(); // wrap around
                    echoesDone++;                 // count one repetition completed
                }

                return out;
            }
        } else {
            float delayed = buffer[writePos];
            float out = inputSample + delayed;
            buffer[writePos] = inputSample + delayed * decay;
            writePos = (writePos + 1) % buffer.size();
            return out;
        }
    }
};
