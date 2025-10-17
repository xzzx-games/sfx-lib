#pragma once

#include <map>
#include <iostream>
#include <string>
#include <vector>
#include <sstream>
#include <memory>
#include "voice.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <limits>
#include <cstdint>
#include "filewriter.hpp"
#include "fileloader.hpp"
#include "lfo.hpp"
#include "adsr.hpp"


struct Command {
    int time;
    std::string name;
    std::vector<std::string> args;
};

struct EmbeddedSample {
    std::vector<float> samples;
    int sampleRate = 44100;
};

// Utility functions for parsing
WaveType parseWaveType(const std::string& str) {
    if (str == "W_SQUARE") return W_SQUARE;
    if (str == "W_SINE") return W_SINE;
    if (str == "W_TRIANGLE") return W_TRIANGLE;
    if (str == "W_SAW_ASC") return W_SAW_ASC;
    if (str == "W_SAW_DESC") return W_SAW_DESC;
    if (str == "W_NOISE") return W_NOISE;
    if (str == "W_CUSTOM") return W_CUSTOM;
    if (str == "W_WAVETABLE") return W_WAVETABLE;
    throw std::invalid_argument("Invalid wave type: " + str);
}

ModTarget parseModTarget(const std::string& str) {
    if (str == "MOD_FREQ") return MOD_FREQ;
    if (str == "MOD_DUTY") return MOD_DUTY;
    if (str == "MOD_AMP") return MOD_AMP;
    if (str == "MOD_ECHO_DELAY") return MOD_ECHO_DELAY;
    if (str == "MOD_ECHO_DECAY") return MOD_ECHO_DECAY;
    if (str == "MOD_ECHO_MIX") return MOD_ECHO_MIX;
    if (str == "MOD_DEPTH") return MOD_DEPTH;
    if (str == "MOD_RATE") return MOD_RATE;
    if (str == "MOD_FILTER_CUTOFF") return MOD_FILTER_CUTOFF;
    if (str == "MOD_FILTER_RES") return MOD_FILTER_RES;
    throw std::invalid_argument("Invalid modulation target: " + str);
}

bool parseBool(const std::string& str) {
    if (str == "true" || str == "1") return true;
    if (str == "false" || str == "0") return false;
    throw std::invalid_argument("Invalid boolean value: " + str);
}

double parseDouble(const std::string& str) {
    try {
        return std::stod(str);
    } catch (const std::exception&) {
        throw std::invalid_argument("Invalid number: " + str);
    }
}

uint32_t parseUint32(const std::string& str) {
    try {
        size_t idx = 0;
        unsigned long value = std::stoul(str, &idx, 0);
        if (idx != str.size()) {
            throw std::invalid_argument("Trailing characters");
        }
        if (value > std::numeric_limits<uint32_t>::max()) {
            throw std::out_of_range("Value exceeds 32-bit range");
        }
        return static_cast<uint32_t>(value);
    } catch (const std::exception&) {
        throw std::invalid_argument("Invalid uint32: " + str);
    }
}

// Parse target path like "v1.lfo1" or "v1"
std::pair<std::string, std::string> parseTargetPath(const std::string& path) {
    size_t dotPos = path.find('.');
    if (dotPos == std::string::npos) {
        return {path, ""};
    }
    return {path.substr(0, dotPos), path.substr(dotPos + 1)};
}

Command parseCommand(const std::string& input) {
    Command cmd;

    // Split on first colon to separate time and the rest
    size_t colonPos = input.find(':');
    if (colonPos == std::string::npos) {
        throw std::invalid_argument("Invalid format: no colon found");
    }

    // Extract time (convert substring before colon to int)
    std::string timeStr = input.substr(0, colonPos);
    cmd.time = std::stoi(timeStr);

    // Extract the rest (after colon)
    std::string rest = input.substr(colonPos + 1);

    // Find the command name (text before first comma or entire rest if no comma)
    size_t commaPos = rest.find(',');
    if (commaPos == std::string::npos) {
        // No arguments, just command name
        cmd.name = rest;
        return cmd;
    }

    // Extract command name
    cmd.name = rest.substr(0, commaPos);

    // Extract and split arguments (after first comma)
    std::string argsStr = rest.substr(commaPos + 1);

    // Split arguments on commas
    std::stringstream ss(argsStr);
    std::string arg;
    while (std::getline(ss, arg, ',')) {
        cmd.args.push_back(arg);
    }

    return cmd;
}

std::vector<float> parseSampleList(const std::string& packed) {
    std::vector<float> samples;
    std::stringstream ss(packed);
    std::string token;
    while (std::getline(ss, token, '|')) {
        if (token.empty()) continue;
        size_t first = token.find_first_not_of(" \t");
        if (first == std::string::npos) continue;
        size_t last = token.find_last_not_of(" \t");
        std::string trimmed = token.substr(first, last - first + 1);
        if (trimmed.empty()) continue;
        samples.push_back(static_cast<float>(parseDouble(trimmed)));
    }
    return samples;
}

struct SfxInstance {
    float sampleRate = 44100;
    float globalVolume = 1.0f;
    std::map<std::string, Voice> voices;
    // Standalone modulators for chaining
    std::map<std::string, std::shared_ptr<ModSource>> modulators;
    // Timing is given in milliseconds
    std::map<int, std::vector<Command>> commands;
    int count = 0;
    bool done = false;
    double msAccumulator = 0.0;
    int lastProcessedMs = -1;
    int lastCommandMs = 0;
    std::filesystem::path sampleBasePath = std::filesystem::current_path();
    std::map<std::string, EmbeddedSample> embeddedSamples;

    SfxInstance() = default;

    explicit SfxInstance(const std::string& text, const std::filesystem::path& basePath = std::filesystem::current_path())
        : sampleBasePath(basePath) {
        std::stringstream ss(text);
        std::string line;
        
        while (std::getline(ss, line)) {
            if (line.empty()) continue;
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line[0] == '#' || (line.size() > 1 && line[0] == '/' && line[1] == '/')) {
                continue;
            }
            try {
                Command cmd = parseCommand(line);
                commands[cmd.time].push_back(cmd);
                lastCommandMs = std::max(lastCommandMs, cmd.time);
            } catch (const std::exception& e) {
                std::cerr << "Error parsing line: '" << line << "' - " << e.what() << std::endl;
            }
        }
    }

    void setSampleBasePath(const std::filesystem::path& base) {
        sampleBasePath = base;
    }

    void setVoiceSampleFromFile(const std::string& voiceId,
                                const std::filesystem::path& path,
                                double rootFreq,
                                int loopStart = -1,
                                int loopEnd = -1) {
        auto it = voices.find(voiceId);
        if (it == voices.end()) throw std::invalid_argument("Voice not found: " + voiceId);
        WavData wav = loadWav(path.string(), loopStart, loopEnd);
        it->second.setWavetable(wav, W_WAVETABLE, rootFreq);
    }

    void setVoiceCustomWave(const std::string& voiceId, const std::vector<float>& samples, int sampleRate, double rootFreq) {
        auto it = voices.find(voiceId);
        if (it == voices.end()) throw std::invalid_argument("Voice not found: " + voiceId);
        WavData wav;
        wav.samples = samples;
        wav.sampleRate = sampleRate;
        wav.loopStart = 0;
        wav.loopEnd = static_cast<int>(samples.size());
        it->second.setWavetable(wav, W_CUSTOM, rootFreq);
    }

    void toFile(std::string filename) {
        std::vector<float> out;
        // Default to six seconds
        int total = sampleRate * 6;
        // Otherwise, find timing of the last command, assume it is "done"
        if (lastCommandMs > 0) {
            total = static_cast<int>((lastCommandMs / 1000.0f) * sampleRate);
        }
        out.reserve(total);
        for (int i = 0; i < total; i++) {
            out.push_back(process());
        }

        std::string path = filename + ".wav";

        writeWav(path.c_str(), out, sampleRate);
        std::cout << "Success\n";
    }

    bool isDone() const { return done; }

    std::vector<float> getSamples(int sampleCount) {
        std::vector<float> samples;
        samples.reserve(sampleCount);
        for (int i = 0; i < sampleCount && !done; i++) {
            samples.push_back(process());
        }
        return samples;
    }

    float process() {
        if (done) return 0.0f;

        msAccumulator += 1000.0 / sampleRate;
        int targetMs = static_cast<int>(msAccumulator);
        while (lastProcessedMs < targetMs) {
            ++lastProcessedMs;
            auto it = commands.find(lastProcessedMs);
            if (it != commands.end()) {
                for (auto command : it->second) {
                    processCommand(command);
                }
            }
        }

        float sample = 0.0f;
        if (!voices.empty()) {
            for (auto& v : voices) {
                sample += v.second.process(sampleRate);
            }
            sample = std::clamp(sample * globalVolume, -1.0f, 1.0f);
        }
        count++;
        return sample;
    }

private:
    // Helper method to get or create a modulator (for chaining)
    std::shared_ptr<ModSource> getOrCreateModulator(const std::string& voiceId, const std::string& modId) {
        // Check standalone modulators first
        std::string fullId = voiceId + "." + modId;
        if (modulators.find(fullId) != modulators.end()) {
            return modulators[fullId];
        }

        // Check voice modulators
        if (voices.find(voiceId) != voices.end()) {
            auto& voice = voices[voiceId];
            if (voice.modSources.find(modId) != voice.modSources.end()) {
                return voice.modSources[modId].first;
            }
        }
        return nullptr;
    }

    // Helper to find modulator in LFO or ADSR
    std::shared_ptr<ModSource> findModulatorInChain(const std::string& voiceId, const std::string& modPath) {
        auto [parentMod, childMod] = parseTargetPath(modPath);

        // Get the parent modulator
        auto parentModSource = getOrCreateModulator(voiceId, parentMod);
        if (!parentModSource) return nullptr;

        // If no child, return parent
        if (childMod.empty()) return parentModSource;

        // Check if parent is LFO and has the child modulator
        if (auto lfo = std::dynamic_pointer_cast<LFO>(parentModSource)) {
            if (lfo->modSources.find(childMod) != lfo->modSources.end()) {
                return lfo->modSources[childMod].first;
            }
        }

        return nullptr;
    }

public:
    void processCommand(const Command& command) {
        auto& name = command.name;
        auto& args = command.args;

        try {
            // Voice commands
            if (name == "add_voice") {
                if (args.size() < 1) throw std::invalid_argument("add_voice requires voice_id");

                WaveType waveType = args.size() > 1 ? parseWaveType(args[1]) : W_TRIANGLE;
                double freq = args.size() > 2 ? parseDouble(args[2]) : 220.0;
                double amp = args.size() > 3 ? parseDouble(args[3]) : 0.3;

                voices[args[0]] = Voice(waveType, freq, amp);
                voices[args[0]].setWaveType(waveType);
                voices[args[0]].init(sampleRate);
            }
            else if (name == "set_noise_params") {
                if (args.size() < 4) throw std::invalid_argument("set_noise_params requires voice_id,seed,taps,width");
                auto voiceIt = voices.find(args[0]);
                if (voiceIt == voices.end()) throw std::invalid_argument("Voice not found: " + args[0]);

                uint32_t seed = parseUint32(args[1]);
                uint32_t taps = parseUint32(args[2]);
                uint32_t width = parseUint32(args[3]);

                voiceIt->second.setNoiseConfig(seed, taps, width);
            }
            else if (name == "set_voice_sample") {
                if (args.size() < 2) throw std::invalid_argument("set_voice_sample requires voice_id,path[,root_freq,loop_start,loop_end]");
                auto voiceIt = voices.find(args[0]);
                if (voiceIt == voices.end()) throw std::invalid_argument("Voice not found: " + args[0]);

                bool embedded = !args[1].empty() && args[1][0] == '@';
                std::filesystem::path requested(args[1]);
                std::filesystem::path resolved = requested;

                double rootFreq = voiceIt->second.baseFreq;
                if (args.size() > 2) {
                    rootFreq = parseDouble(args[2]);
                }

                int loopStart = -1;
                int loopEnd = -1;
                if (args.size() > 3) {
                    loopStart = static_cast<int>(std::lround(parseDouble(args[3])));
                }
                if (args.size() > 4) {
                    loopEnd = static_cast<int>(std::lround(parseDouble(args[4])));
                }

                if (embedded) {
                    std::string key = requested.string().substr(1);
                    auto embedIt = embeddedSamples.find(key);
                    if (embedIt == embeddedSamples.end()) {
                        throw std::invalid_argument("Embedded sample not found: " + key);
                    }
                    const auto& stored = embedIt->second;
                    std::vector<float> slice = stored.samples;
                    if (loopStart >= 0 || loopEnd >= 0) {
                        int start = loopStart >= 0 ? loopStart : 0;
                        int end = loopEnd >= 0 ? loopEnd : static_cast<int>(slice.size());
                        start = std::clamp(start, 0, static_cast<int>(slice.size()));
                        end = std::clamp(end, 0, static_cast<int>(slice.size()));
                        if (end <= start) {
                            end = std::min(start + 1, static_cast<int>(slice.size()));
                        }
                        slice = std::vector<float>(slice.begin() + start, slice.begin() + end);
                    }
                    setVoiceCustomWave(args[0], slice, stored.sampleRate, rootFreq);
                } else {
                    if (resolved.is_relative()) {
                        resolved = sampleBasePath / resolved;
                    }
                    std::error_code ec;
                    auto normalized = std::filesystem::weakly_canonical(resolved, ec);
                    if (!ec) {
                        resolved = normalized;
                    }
                    setVoiceSampleFromFile(args[0], resolved, rootFreq, loopStart, loopEnd);
                }
            }
            else if (name == "define_sample") {
                if (args.size() < 3) throw std::invalid_argument("define_sample requires sample_id,sample_rate,values");
                EmbeddedSample sample;
                sample.sampleRate = static_cast<int>(std::lround(parseDouble(args[1])));
                sample.samples = parseSampleList(args[2]);
                if (sample.samples.empty()) {
                    throw std::invalid_argument("define_sample values empty for " + args[0]);
                }
                embeddedSamples[args[0]] = std::move(sample);
            }
            else if (name == "note_on") {
                if (args.size() < 2) throw std::invalid_argument("note_on requires voice_id,frequency");
                if (voices.find(args[0]) == voices.end()) throw std::invalid_argument("Voice not found: " + args[0]);

                voices[args[0]].noteOn(parseDouble(args[1]));
            }
            else if (name == "note_off") {
                if (args.size() < 1) throw std::invalid_argument("note_off requires voice_id");
                if (voices.find(args[0]) == voices.end()) throw std::invalid_argument("Voice not found: " + args[0]);

                voices[args[0]].noteOff();
            }
            else if (name == "remove_voice") {
                if (args.size() < 1) throw std::invalid_argument("remove_voice requires voice_id");
                voices.erase(args[0]);
            }

            // Modulator commands with chaining support
            else if (name == "add_lfo") {
                if (args.size() < 2) throw std::invalid_argument("add_lfo requires voice_id,lfo_id");

                auto [voiceId, modPath] = parseTargetPath(args[0]);
                std::string lfoId = args[1];

                WaveType waveType = args.size() > 2 ? parseWaveType(args[2]) : W_TRIANGLE;
                double rate = args.size() > 3 ? parseDouble(args[3]) : 1.0;
                double depth = args.size() > 4 ? parseDouble(args[4]) : 1.0;
                bool bipolar = args.size() > 5 ? parseBool(args[5]) : true;
                bool sampleHold = args.size() > 6 ? parseBool(args[6]) : false;
                double shRate = args.size() > 7 ? parseDouble(args[7]) : 0.10;
                double duty = args.size() > 8 ? parseDouble(args[8]) : 0.5;

                auto lfo = std::make_shared<LFO>(waveType, rate, depth, bipolar, sampleHold, shRate, duty);
                lfo->init(sampleRate);

                if (modPath.empty()) {
                    // Add to voice
                    if (voices.find(voiceId) == voices.end()) throw std::invalid_argument("Voice not found: " + voiceId);
                    voices[voiceId].addModSource(lfoId, lfo);
                } else {
                    // Add to another modulator (chaining)
                    auto parentMod = getOrCreateModulator(voiceId, modPath);
                    if (!parentMod) throw std::invalid_argument("Parent modulator not found: " + voiceId + "." + modPath);

                    if (auto parentLfo = std::dynamic_pointer_cast<LFO>(parentMod)) {
                        parentLfo->addModSource(lfoId, lfo);
                    } else {
                        throw std::invalid_argument("Parent modulator does not support chaining: " + args[0]);
                    }
                }

                // Store in standalone modulators for future reference
                modulators[voiceId + "." + lfoId] = lfo;
            }
            else if (name == "add_adsr") {
                if (args.size() < 2) throw std::invalid_argument("add_adsr requires voice_id,adsr_id");

                auto [voiceId, modPath] = parseTargetPath(args[0]);
                std::string adsrId = args[1];

                double attack = args.size() > 2 ? parseDouble(args[2]) : 0.1;
                double decay = args.size() > 3 ? parseDouble(args[3]) : 0.1;
                double sustain = args.size() > 4 ? parseDouble(args[4]) : 0.7;
                double release = args.size() > 5 ? parseDouble(args[5]) : 0.3;
                double amount = args.size() > 6 ? parseDouble(args[6]) : 1.0;

                auto adsr = std::make_shared<ADSR>(attack, decay, sustain, release, amount);
                adsr->init(sampleRate);

                if (modPath.empty()) {
                    // Add to voice
                    if (voices.find(voiceId) == voices.end()) throw std::invalid_argument("Voice not found: " + voiceId);
                    voices[voiceId].addModSource(adsrId, adsr);
                } else {
                    // Add to another modulator (chaining)
                    auto parentMod = getOrCreateModulator(voiceId, modPath);
                    if (!parentMod) throw std::invalid_argument("Parent modulator not found: " + voiceId + "." + modPath);

                    if (auto parentLfo = std::dynamic_pointer_cast<LFO>(parentMod)) {
                        parentLfo->addModSource(adsrId, adsr);
                    } else {
                        throw std::invalid_argument("Parent modulator does not support chaining: " + args[0]);
                    }
                }

                // Store in standalone modulators for future reference
                modulators[voiceId + "." + adsrId] = adsr;
            }
            else if (name == "remove_mod") {
                if (args.size() < 2) throw std::invalid_argument("remove_mod requires voice_id,mod_id");

                auto [voiceId, modPath] = parseTargetPath(args[0]);
                std::string modId = args[1];

                if (modPath.empty()) {
                    // Remove from voice
                    if (voices.find(voiceId) != voices.end()) {
                        voices[voiceId].removeModSource(modId);
                    }
                } else {
                    // Remove from parent modulator
                    auto parentMod = getOrCreateModulator(voiceId, modPath);
                    if (auto parentLfo = std::dynamic_pointer_cast<LFO>(parentMod)) {
                        parentLfo->removeModSource(modId);
                    }
                }

                // Remove from standalone modulators
                modulators.erase(voiceId + "." + modId);
            }
            else if (name == "mod_target") {
                if (args.size() < 3) throw std::invalid_argument("mod_target requires voice_id,mod_id,target");

                auto [voiceId, modPath] = parseTargetPath(args[0]);
                std::string modId = args[1];
                ModTarget target = parseModTarget(args[2]);

                if (voices.find(voiceId) == voices.end()) throw std::invalid_argument("Voice not found: " + voiceId);

                auto& voice = voices[voiceId];
                if (modPath.empty()) {
                    // Update voice modulator target
                    if (voice.modSources.find(modId) != voice.modSources.end()) {
                        voice.modSources[modId].second = target;
                    }
                } else {
                    // Update nested modulator target
                    auto parentMod = getOrCreateModulator(voiceId, modPath);
                    if (auto parentLfo = std::dynamic_pointer_cast<LFO>(parentMod)) {
                        if (parentLfo->modSources.find(modId) != parentLfo->modSources.end()) {
                            parentLfo->modSources[modId].second = target;
                        }
                    }
                }
            }

            // Effect commands
            else if (name == "add_echo") {
                if (args.size() < 1) throw std::invalid_argument("add_echo requires voice_id");
                if (voices.find(args[0]) == voices.end()) throw std::invalid_argument("Voice not found: " + args[0]);

                float size = args.size() > 1 ? parseDouble(args[1]) : 1.0f;
                float delay = args.size() > 2 ? parseDouble(args[2]) : 0.5f;
                int reps = args.size() > 3 ? (int)parseDouble(args[3]) : 3;
                float decay = args.size() > 4 ? parseDouble(args[4]) : 0.5f;
                bool cutoff = args.size() > 5 ? parseBool(args[5]) : false;

                Echo echo;
                echo.init(size, delay, decay, reps, cutoff, sampleRate);
                voices[args[0]].addEcho(echo);
            }
            else if (name == "remove_echo") {
                if (args.size() < 1) throw std::invalid_argument("remove_echo requires voice_id");
                if (voices.find(args[0]) != voices.end()) {
                    voices[args[0]].removeEcho();
                }
            }
            else if (name == "add_filter") {
                if (args.size() < 1) throw std::invalid_argument("add_filter requires voice_id");
                if (voices.find(args[0]) == voices.end()) throw std::invalid_argument("Voice not found: " + args[0]);

                float cutoff = args.size() > 1 ? static_cast<float>(parseDouble(args[1])) : 20000.0f;
                float resonance = args.size() > 2 ? static_cast<float>(parseDouble(args[2])) : 0.0f;

                // Set the voice's base filter parameters
                voices[args[0]].baseFilterCutoff = cutoff;
                voices[args[0]].baseFilterRes = resonance;

                // Create and add the filter
                Filter filter;
                filter.cutoff = cutoff;
                filter.resonance = resonance;
                filter.enabled = true;
                filter.init(sampleRate);
                voices[args[0]].addFilter(filter);
            }
            else if (name == "remove_filter") {
                if (args.size() < 1) throw std::invalid_argument("remove_filter requires voice_id");
                if (voices.find(args[0]) != voices.end()) {
                    voices[args[0]].removeFilter();
                }
            }

            // Playback control commands
            else if (name == "done") {
                done = true;
            }
            else if (name == "set_sample_rate") {
                if (args.size() < 1) throw std::invalid_argument("set_sample_rate requires rate");
                sampleRate = parseDouble(args[0]);

                // Update all voices and modulators
                for (auto& v : voices) {
                    v.second.init(sampleRate);
                }
                for (auto& m : modulators) {
                    m.second->init(sampleRate);
                }
            }
            else if (name == "set_global_volume") {
                if (args.size() < 1) throw std::invalid_argument("set_global_volume requires level");
                globalVolume = parseDouble(args[0]);
            }

            // Parameter modification commands (basic implementation)
            else if (name == "set_voice_param") {
                if (args.size() < 3) throw std::invalid_argument("set_voice_param requires voice_id,param,value");
                if (voices.find(args[0]) == voices.end()) throw std::invalid_argument("Voice not found: " + args[0]);

                auto& voice = voices[args[0]];
                std::string param = args[1];
                double value = parseDouble(args[2]);

                if (param == "frequency" || param == "freq") voice.baseFreq = value;
                else if (param == "amplitude" || param == "amp") voice.baseAmp = value;
                else if (param == "duty") voice.baseDuty = value;
                else throw std::invalid_argument("Unknown voice parameter: " + param);
            }

            else {
                throw std::invalid_argument("Unknown command: " + name);
            }
        }
        catch (const std::exception& e) {
            std::cerr << "Error processing command '" << name << "': " << e.what() << std::endl;
        }
    }
};
