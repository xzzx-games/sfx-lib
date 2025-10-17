#pragma once

#include <fstream>
#include <cstdint>
#include <vector>
#include <stdexcept>

struct WavData {
    std::vector<float> samples;
    int sampleRate = 44100;
    int loopStart = -1;
    int loopEnd = -1;
};

inline WavData loadWav(const std::string &filename, int manualLoopPoint = -1, int manualLoopEnd = -1) {
    WavData result;

    std::ifstream f(filename, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open WAV file: " + filename);

    char riff[4]; f.read(riff, 4);
    if (std::string(riff,4) != "RIFF") throw std::runtime_error("Not a RIFF file");

    f.ignore(4); // file size
    char wave[4]; f.read(wave, 4);
    if (std::string(wave,4) != "WAVE") throw std::runtime_error("Not a WAVE file");

    int16_t audioFormat = 1, numChannels = 1, bitsPerSample = 16;
    int32_t sampleRate = 44100;
    std::vector<uint8_t> rawData;

    while (f && !f.eof()) {
        char chunkId[4]; f.read(chunkId,4);
        uint32_t chunkSize; f.read(reinterpret_cast<char*>(&chunkSize),4);
        if (!f) break;

        std::string id(chunkId,4);

        if (id == "fmt ") {
            f.read(reinterpret_cast<char*>(&audioFormat),2);
            f.read(reinterpret_cast<char*>(&numChannels),2);
            f.read(reinterpret_cast<char*>(&sampleRate),4);
            f.ignore(6);
            f.read(reinterpret_cast<char*>(&bitsPerSample),2);
            if (chunkSize > 16) f.ignore(chunkSize-16);
        }
        else if (id == "data") {
            rawData.resize(chunkSize);
            f.read(reinterpret_cast<char*>(rawData.data()), chunkSize);
        }
        else if (id == "smpl") {
            f.ignore(28);
            uint32_t numLoops; f.read(reinterpret_cast<char*>(&numLoops),4);
            f.ignore(4);
            if (numLoops > 0) {
                f.ignore(4);
                uint32_t loopType; f.read(reinterpret_cast<char*>(&loopType),4);
                uint32_t loopStart; f.read(reinterpret_cast<char*>(&loopStart),4);
                uint32_t loopEnd;   f.read(reinterpret_cast<char*>(&loopEnd),4);
                result.loopStart = loopStart;
                result.loopEnd = loopEnd;
                f.ignore(chunkSize - 44);
            } else {
                f.ignore(chunkSize - 32);
            }
        }
        else {
            f.ignore(chunkSize);
        }
    }
    
    if (audioFormat != 1) throw std::runtime_error("Only PCM supported");
    if (numChannels != 1) throw std::runtime_error("Only mono supported");

    result.sampleRate = sampleRate;

    if (bitsPerSample == 8) {
        for (size_t i=0;i<rawData.size();i++) {
            float v = (rawData[i] - 128) / 128.0f;
            result.samples.push_back(v);
        }
    }
    else if (bitsPerSample == 16) {
        for (size_t i=0;i<rawData.size();i+=2) {
            int16_t s = rawData[i] | (rawData[i+1] << 8);
            result.samples.push_back(s / 32768.0f);
        }
    }

    if (manualLoopPoint >= 0) {
        result.loopStart = manualLoopPoint;
        if (manualLoopEnd >= 0 && manualLoopEnd > manualLoopPoint && manualLoopEnd <= static_cast<int>(result.samples.size())) {
            result.loopEnd = manualLoopEnd;
        } else {
            result.loopEnd = static_cast<int>(result.samples.size());
        }
    } else if (result.loopStart >= 0) {
        if (result.loopEnd <= result.loopStart || result.loopEnd > static_cast<int>(result.samples.size())) {
            result.loopEnd = static_cast<int>(result.samples.size());
        }
    }

    return result;
}

inline std::vector<float> loadWavMono(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Could not open file");

    char riff[4]; f.read(riff, 4);
    f.ignore(4); // file size
    char wave[4]; f.read(wave, 4);
    if (std::string(riff, 4) != "RIFF" || std::string(wave, 4) != "WAVE")
        throw std::runtime_error("Not a WAV file");

    uint16_t audioFormat = 0, numChannels = 0, bitsPerSample = 0;
    uint32_t sampleRate = 0, dataSize = 0;
    std::vector<char> data;

    // Parse chunks
    while (f) {
        char chunkId[4];
        uint32_t chunkSize = 0;
        f.read(chunkId, 4);
        f.read(reinterpret_cast<char*>(&chunkSize), 4);
        if (!f) break;

        std::string id(chunkId, 4);

        if (id == "fmt ") {
            f.read(reinterpret_cast<char*>(&audioFormat), 2);
            f.read(reinterpret_cast<char*>(&numChannels), 2);
            f.read(reinterpret_cast<char*>(&sampleRate), 4);
            f.ignore(6); // byte rate + block align
            f.read(reinterpret_cast<char*>(&bitsPerSample), 2);
            f.ignore(chunkSize - 16);
        } else if (id == "data") {
            data.resize(chunkSize);
            f.read(data.data(), chunkSize);
            dataSize = chunkSize;
        } else {
            f.ignore(chunkSize); // skip unknown chunk
        }
    }

    if (audioFormat != 1) throw std::runtime_error("Only PCM supported");
    if (numChannels != 1) throw std::runtime_error("Only mono supported");

    std::vector<float> out;

    if (bitsPerSample == 8) {
        out.resize(dataSize);
        for (size_t i = 0; i < data.size(); i++) {
            uint8_t sample = static_cast<uint8_t>(data[i]);
            out[i] = (sample - 128) / 128.0f;
        }
    } else if (bitsPerSample == 16) {
        size_t n = dataSize / 2;
        out.resize(n);
        for (size_t i = 0; i < n; i++) {
            int16_t s = *reinterpret_cast<int16_t*>(&data[i * 2]);
            out[i] = s / 32768.0f;
        }
    } else {
        throw std::runtime_error("Only 8 or 16 bit supported");
    }

    return out;
}
