#pragma once

#include <cstdint>
#include <vector>
#include <cmath>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <random>

inline void writeWav(const char* filename, const std::vector<float>& samples, int sampleRate=44100) {
    std::ofstream f(filename, std::ios::binary);
    int dataSize = (int)samples.size() * 2;
    f.write("RIFF",4);
    int32_t chunkSize = 36 + dataSize; f.write((char*)&chunkSize,4);
    f.write("WAVEfmt ",8);
    int32_t subchunk1Size=16; f.write((char*)&subchunk1Size,4);
    int16_t audioFormat=1; f.write((char*)&audioFormat,2);
    int16_t numChannels=1; f.write((char*)&numChannels,2);
    int32_t sr=sampleRate; f.write((char*)&sr,4);
    int32_t byteRate=sr*2; f.write((char*)&byteRate,4);
    int16_t blockAlign=2; f.write((char*)&blockAlign,2);
    int16_t bitsPerSample=16; f.write((char*)&bitsPerSample,2);
    f.write("data",4);
    f.write((char*)&dataSize,4);
    for(float s : samples) {
        int32_t iv = (int32_t)std::lrint(s * 32767.0f);
        if(iv > 32767) iv = 32767;
        if(iv < -32768) iv = -32768;
        int16_t v = (int16_t)iv;
        f.write((char*)&v, 2);
    }
}
