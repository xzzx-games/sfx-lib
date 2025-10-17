#include <portaudio.h>
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>
#include <vector>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <memory>
#include <string>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <cstring>
#include <functional>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <ctime>
#include <cctype>
#include <system_error>
#include <limits>
#include <random>
#include <cstdint>
#define _USE_MATH_DEFINES
#include <cmath>
#include "sfx_instance.hpp"

bool SliderFloatWithInput(const char* label, float& value, float minValue, float maxValue,
                          const char* format = "%.3f", ImGuiSliderFlags flags = 0);
bool SliderIntWithInput(const char* label, int& value, int minValue, int maxValue,
                        const char* format = "%d", ImGuiSliderFlags flags = 0);

// ---- Audio State ----
constexpr int SAMPLE_RATE = 44100;
constexpr int FRAMES_PER_BUFFER = 256;

// Application state
enum AppMode { MODE_REALTIME, MODE_DSL };

struct CustomWaveState {
    int resolution = 256;
    int sampleRate = 44100;
    std::vector<float> samples;
    int lastDrawIndex = -1;
    float lastDrawValue = 0.0f;
};

constexpr float TWO_PI_F = 6.28318530717958647692f;

struct LFOParams {
    std::string name;
    bool enabled = false;
    float rate = 2.0f;
    float depth = 20.0f; // More reasonable default
    int waveType = 2; // W_TRIANGLE
    bool bipolar = true;
    bool sampleHold = false;
    float sampleHoldRate = 0.1f;
    float duty = 0.5f;
    int target = 0; // MOD_FREQ
    int chainToIndex = -1; // Index of LFO to chain to (-1 = voice)
};

struct ADSRParams {
    std::string name;
    bool enabled = false;
    float attack = 0.1f;
    float decay = 0.1f;
    float sustain = 0.7f;
    float release = 0.3f;
    float amount = 1.0f;
    int target = 2; // MOD_AMP
    int chainToIndex = -1; // Index of LFO to chain to (-1 = voice)
};

struct VoiceParams {
    std::string id;
    bool enabled = true;
    int waitMs = 0;
    float freq = 440.0f;
    float amp = 0.3f;
    int waveType = 0; // W_SQUARE
    float duty = 0.5f;
    std::vector<LFOParams> lfos;
    std::vector<ADSRParams> adsrs;
    int nextLfoNumber = 1;
    int nextAdsrNumber = 1;
    bool echoEnabled = false;
    float echoSize = 0.5f;
    float echoDelay = 0.2f;
    int echoReps = 3;
    float echoDecay = 0.6f;
    bool echoCutoff = false;

    // Filter parameters
    bool filterEnabled = false;
    float filterCutoff = 20000.0f;
    float filterResonance = 0.0f;

    CustomWaveState customWave;
    bool customWaveDirty = true;
    std::filesystem::path customWaveExportPath;
    int selectedSampleIndex = -1;
    std::filesystem::path selectedSamplePath;
    std::string selectedSampleName;
    double sampleRootFrequency = 440.0;
    bool sampleLoopEnabled = false;
    int sampleLoopStart = 0;
    int sampleLoopEnd = 0;
    int sampleFrameCount = 0;
    int sampleSampleRate = 44100;
    double sampleDurationSeconds = 0.0;
    std::string sampleStatus;
    uint32_t noiseSeed = 12345u;
    uint32_t noiseTaps = 0xB400u;
    int noiseWidth = 16;
};

struct AppState {
    AppMode currentMode = MODE_REALTIME;

    // Real-time mode state
    std::unique_ptr<SfxInstance> realtimeSfx;
    bool realtimeActive = false;
    std::string realtimeStatus;

    // Voice configurations
    std::vector<VoiceParams> voices;
    int selectedVoiceIndex = 0;
    int nextVoiceNumber = 1;

    // DSL mode state
    std::unique_ptr<SfxInstance> dslSfx;
    char dslText[8192] = "# Example DSL\n0:add_voice,v1,W_TRIANGLE,440,0.3\n100:add_lfo,v1,lfo1,W_SAW_ASC,2.0,50,true,false\n500:note_on,v1,440\n2000:done";
    bool dslPlaying = false;
    std::string dslErrors;
    std::string dslStatus;
    char dslExportName[256] = "";
    char wavExportFilename[256] = "";
    int selectedImportFile = 0;
    std::vector<std::string> importFiles;
    std::vector<std::string> sampleFiles;
    std::filesystem::path sampleDirectory = std::filesystem::current_path() / "samples";
    std::filesystem::path dslBasePath = std::filesystem::current_path() / "sfx-library";

    // Audio output
    std::atomic<bool> audioEnabled{false};
    float globalGain = 0.5f;
} appState;

std::mutex sfxMutex;

// Helper functions for voice and modulator management
LFOParams makeDefaultLfo(VoiceParams& voice, bool enabled = false) {
    LFOParams lfo;
    lfo.name = "lfo" + std::to_string(voice.nextLfoNumber++);
    lfo.enabled = enabled;
    lfo.chainToIndex = -1;
    return lfo;
}

ADSRParams makeDefaultAdsr(VoiceParams& voice, bool enabled = false) {
    ADSRParams adsr;
    adsr.name = "env" + std::to_string(voice.nextAdsrNumber++);
    adsr.enabled = enabled;
    adsr.chainToIndex = -1;
    adsr.amount = 1.0f;
    return adsr;
}

void ensureVoiceDefaults(VoiceParams& voice) {
    if (voice.lfos.empty()) {
        voice.lfos.push_back(makeDefaultLfo(voice));
    }
    if (voice.adsrs.empty()) {
        voice.adsrs.push_back(makeDefaultAdsr(voice));
    }
}

VoiceParams makeDefaultVoice(const std::string& id) {
    VoiceParams voice;
    voice.id = id;
    voice.freq = 440.0f;
    voice.amp = 0.3f;
    voice.waveType = 0;
    voice.duty = 0.5f;
    voice.waitMs = 0;
    voice.nextLfoNumber = 1;
    voice.nextAdsrNumber = 1;
    voice.noiseSeed = 12345u;
    voice.noiseTaps = 0xB400u;
    voice.noiseWidth = 16;
    ensureVoiceDefaults(voice);
    return voice;
}

VoiceParams& addVoiceConfig() {
    std::string id = "v" + std::to_string(appState.nextVoiceNumber++);
    VoiceParams voice = makeDefaultVoice(id);
    ensureVoiceDefaults(voice);
    appState.voices.push_back(std::move(voice));
    return appState.voices.back();
}

void removeVoice(size_t index) {
    if (appState.voices.size() <= 1) return;
    if (index >= appState.voices.size()) return;
    appState.voices.erase(appState.voices.begin() + static_cast<long long>(index));
    if (appState.selectedVoiceIndex >= static_cast<int>(appState.voices.size())) {
        appState.selectedVoiceIndex = static_cast<int>(appState.voices.size()) - 1;
    }
}

void addNewLFO(VoiceParams& voice) {
    voice.lfos.push_back(makeDefaultLfo(voice, true));
}

void removeLFO(VoiceParams& voice, int index) {
    if (index < 0 || index >= static_cast<int>(voice.lfos.size())) return;
    voice.lfos.erase(voice.lfos.begin() + index);
    for (auto& lfo : voice.lfos) {
        if (lfo.chainToIndex > index) lfo.chainToIndex--;
        else if (lfo.chainToIndex == index) lfo.chainToIndex = -1;
    }
    for (auto& adsr : voice.adsrs) {
        if (adsr.chainToIndex > index) adsr.chainToIndex--;
        else if (adsr.chainToIndex == index) adsr.chainToIndex = -1;
    }
}

void addNewADSR(VoiceParams& voice) {
    voice.adsrs.push_back(makeDefaultAdsr(voice, true));
}

void removeADSR(VoiceParams& voice, int index) {
    if (index < 0 || index >= static_cast<int>(voice.adsrs.size())) return;
    voice.adsrs.erase(voice.adsrs.begin() + index);
}

void fillSineWave(CustomWaveState& state) {
    if (state.resolution < 2) state.resolution = 2;
    state.samples.resize(state.resolution);
    for (int i = 0; i < state.resolution; ++i) {
        float phase = static_cast<float>(i) / static_cast<float>(state.resolution - 1);
        state.samples[i] = std::sin(phase * TWO_PI_F);
    }
    state.lastDrawIndex = -1;
}

void ensureCustomWaveInitialized(CustomWaveState& state) {
    if (state.samples.empty()) {
        fillSineWave(state);
    } else if (static_cast<int>(state.samples.size()) != state.resolution) {
        int target = state.resolution;
        std::vector<float> resampled;
        auto source = state.samples;
        resampled.resize(std::max(2, target));
        int sourceSize = static_cast<int>(source.size());
        for (int i = 0; i < static_cast<int>(resampled.size()); ++i) {
            float t = static_cast<float>(i) / static_cast<float>(resampled.size() - 1);
            float srcPos = t * (sourceSize - 1);
            int idx = static_cast<int>(srcPos);
            int idxNext = std::min(idx + 1, sourceSize - 1);
            float frac = srcPos - static_cast<float>(idx);
            resampled[i] = source[idx] + (source[idxNext] - source[idx]) * frac;
        }
        state.resolution = static_cast<int>(resampled.size());
        state.samples = std::move(resampled);
        state.lastDrawIndex = -1;
    }
}

bool normalizeCustomWaveSampleRate(CustomWaveState& state, double rootFreq) {
    if (state.samples.empty()) return false;
    double freq = std::max(rootFreq, 1.0);
    int sampleCount = std::max<int>(static_cast<int>(state.samples.size()), 2);
    double computedRate = freq * sampleCount;
    double clampedRate = std::clamp(computedRate, 1.0, static_cast<double>(std::numeric_limits<int>::max()));
    int newRate = static_cast<int>(std::lround(clampedRate));
    if (state.sampleRate != newRate) {
        state.sampleRate = newRate;
        return true;
    }
    return false;
}

bool drawCustomWaveEditor(const char* id, CustomWaveState& state, double rootFreq, bool& dirtyFlag) {
    ensureCustomWaveInitialized(state);
    if (normalizeCustomWaveSampleRate(state, rootFreq)) {
        dirtyFlag = true;
    }
    bool modified = false;

    int resolution = state.resolution;
    ImGui::SetNextItemWidth(200);
    if (SliderIntWithInput("Samples", resolution, 16, 2048, "%d", ImGuiSliderFlags_AlwaysClamp)) {
        state.resolution = resolution;
        ensureCustomWaveInitialized(state);
        if (normalizeCustomWaveSampleRate(state, rootFreq)) {
            dirtyFlag = true;
        }
        modified = true;
    }

    ImVec2 canvasSize(420.0f, 180.0f);
    ImVec2 canvasPos = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, canvasSize, ImGuiButtonFlags_MouseButtonLeft);
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();

    ImVec2 min = canvasPos;
    ImVec2 max = ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y);
    drawList->AddRectFilled(min, max, IM_COL32(30, 30, 30, 255));
    drawList->AddRect(min, max, IM_COL32(80, 80, 80, 255));

    float midY = (min.y + max.y) * 0.5f;
    drawList->AddLine(ImVec2(min.x, midY), ImVec2(max.x, midY), IM_COL32(80, 80, 80, 200));

    auto sampleToY = [&](float value) {
        float normalized = (value + 1.0f) * 0.5f;
        normalized = std::clamp(normalized, 0.0f, 1.0f);
        return max.y + (min.y - max.y) * normalized;
    };

    int sampleCount = static_cast<int>(state.samples.size());
    if (sampleCount > 0) {
        float columnWidth = (sampleCount > 0) ? (canvasSize.x / static_cast<float>(sampleCount)) : canvasSize.x;
        for (int i = 0; i < sampleCount; ++i) {
            float x0 = min.x + columnWidth * static_cast<float>(i);
            float x1 = (i == sampleCount - 1) ? max.x : x0 + columnWidth;
            float value = state.samples[i];
            float sampleY = sampleToY(value);
            float top = std::min(sampleY, midY);
            float bottom = std::max(sampleY, midY);
            if (std::abs(bottom - top) < 1.0f) {
                bottom = top + (value >= 0.0f ? 1.0f : -1.0f);
                if (bottom < top) std::swap(bottom, top);
            }
            ImU32 fillColor = (value >= 0.0f) ? IM_COL32(120, 200, 255, 200) : IM_COL32(255, 140, 120, 200);
            drawList->AddRectFilled(ImVec2(x0, top), ImVec2(x1, bottom), fillColor);
            drawList->AddRect(ImVec2(x0, top), ImVec2(x1, bottom), IM_COL32(200, 220, 235, 255));
        }
    }

    if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        ImVec2 mousePos = ImGui::GetIO().MousePos;
        float x = std::clamp((mousePos.x - min.x) / canvasSize.x, 0.0f, 1.0f);
        float y = std::clamp((mousePos.y - min.y) / canvasSize.y, 0.0f, 1.0f);
        int index = static_cast<int>(x * static_cast<float>(state.samples.size() - 1) + 0.5f);
        float value = std::clamp((1.0f - y) * 2.0f - 1.0f, -1.0f, 1.0f);

        if (index >= 0 && index < static_cast<int>(state.samples.size())) {
            if (state.lastDrawIndex >= 0 && state.lastDrawIndex != index) {
                int start = std::min(state.lastDrawIndex, index);
                int end = std::max(state.lastDrawIndex, index);
                float startValue = state.lastDrawValue;
                for (int i = start; i <= end; ++i) {
                    float t = (end == start) ? 0.0f : static_cast<float>(i - start) / static_cast<float>(end - start);
                    state.samples[i] = startValue + (value - startValue) * t;
                }
            } else {
                state.samples[index] = value;
            }
            state.lastDrawIndex = index;
            state.lastDrawValue = value;
            dirtyFlag = true;
            modified = true;
        }
    } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        state.lastDrawIndex = -1;
    }

    if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        fillSineWave(state);
        dirtyFlag = true;
        modified = true;
    }

    if (ImGui::Button("Reset to Sine")) {
        fillSineWave(state);
        dirtyFlag = true;
        modified = true;
    }

    return modified;
}

std::filesystem::path findSampleDirectory() {
    std::vector<std::filesystem::path> candidates = {
        appState.sampleDirectory,
        appState.dslBasePath / "samples",
        std::filesystem::current_path() / "sfx-library" / "samples",
        std::filesystem::current_path() / "samples"
    };

    for (const auto& candidate : candidates) {
        if (candidate.empty()) continue;
        if (std::filesystem::exists(candidate / "kong_c.wav")) {
            return candidate;
        }
    }

    for (const auto& candidate : candidates) {
        if (!candidate.empty() && std::filesystem::exists(candidate)) {
            return candidate;
        }
    }

    std::error_code ec;
    std::filesystem::path found;
    for (std::filesystem::recursive_directory_iterator it(std::filesystem::current_path(), ec), end;
         it != end && !ec;
         it.increment(ec)) {
        if (it->is_regular_file() && it->path().filename() == "kong_c.wav") {
            found = it->path().parent_path();
            break;
        }
    }
    if (!found.empty()) {
        return found;
    }

    return std::filesystem::current_path() / "samples";
}

void ensureSampleDirectory() {
    auto resolved = findSampleDirectory();
    if (!resolved.empty()) {
        appState.sampleDirectory = resolved;
    }
    std::filesystem::create_directories(appState.sampleDirectory);
}

void clampSampleLoopBounds(VoiceParams& voice) {
    if (voice.sampleFrameCount <= 1) {
        voice.sampleLoopStart = 0;
        voice.sampleLoopEnd = voice.sampleFrameCount;
        return;
    }
    voice.sampleLoopStart = std::clamp(voice.sampleLoopStart, 0, std::max(voice.sampleFrameCount - 1, 0));
    voice.sampleLoopEnd = std::clamp(voice.sampleLoopEnd, 0, voice.sampleFrameCount);
    if (voice.sampleLoopEnd <= voice.sampleLoopStart) {
        voice.sampleLoopEnd = std::min(voice.sampleLoopStart + 1, voice.sampleFrameCount);
    }
}

bool loadSampleMetadata(const std::filesystem::path& path, VoiceParams& voice, std::string& errorOut) {
    if (path.empty()) {
        return false;
    }
    try {
        WavData wav = loadWav(path.string());
        voice.sampleFrameCount = static_cast<int>(wav.samples.size());
        voice.sampleSampleRate = wav.sampleRate;
        voice.sampleDurationSeconds = (voice.sampleSampleRate > 0)
            ? static_cast<double>(voice.sampleFrameCount) / static_cast<double>(voice.sampleSampleRate)
            : 0.0;
        if (wav.loopStart >= 0 && wav.loopEnd > wav.loopStart) {
            voice.sampleLoopEnabled = true;
            voice.sampleLoopStart = wav.loopStart;
            voice.sampleLoopEnd = wav.loopEnd;
        } else {
            if (voice.sampleFrameCount > 0) {
                voice.sampleLoopEnabled = true;
                voice.sampleLoopStart = 0;
                voice.sampleLoopEnd = voice.sampleFrameCount;
            } else {
                voice.sampleLoopEnabled = false;
                voice.sampleLoopStart = 0;
                voice.sampleLoopEnd = 0;
            }
        }
        clampSampleLoopBounds(voice);
        errorOut.clear();
        return true;
    } catch (const std::exception& e) {
        errorOut = std::string("Sample metadata error: ") + e.what();
        voice.sampleFrameCount = 0;
        voice.sampleSampleRate = 44100;
        voice.sampleLoopEnabled = false;
        voice.sampleLoopStart = 0;
        voice.sampleLoopEnd = 0;
        voice.sampleDurationSeconds = 0.0;
        return false;
    }
}

std::vector<std::string> listSampleFiles(const std::filesystem::path& directory) {
    std::vector<std::string> results;
    if (!std::filesystem::exists(directory)) {
        return results;
    }

    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file()) continue;
        auto ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
        if (ext == ".wav") {
            results.push_back(entry.path().filename().string());
        }
    }

    std::sort(results.begin(), results.end());
    return results;
}

void refreshSampleFileList() {
    ensureSampleDirectory();
    auto files = listSampleFiles(appState.sampleDirectory);
    appState.sampleFiles = std::move(files);

    for (auto& voice : appState.voices) {
        int previousIndex = voice.selectedSampleIndex;
        std::string previousName = voice.selectedSampleName;

        if (appState.sampleFiles.empty()) {
            voice.selectedSampleIndex = -1;
            voice.selectedSampleName.clear();
            voice.selectedSamplePath.clear();
            voice.sampleFrameCount = 0;
            voice.sampleLoopEnabled = false;
            voice.sampleLoopStart = 0;
            voice.sampleLoopEnd = 0;
            voice.sampleDurationSeconds = 0.0;
            voice.sampleStatus.clear();
            continue;
        }

        if (!previousName.empty()) {
            auto it = std::find(appState.sampleFiles.begin(), appState.sampleFiles.end(), previousName);
            if (it != appState.sampleFiles.end()) {
                voice.selectedSampleIndex = static_cast<int>(std::distance(appState.sampleFiles.begin(), it));
            } else {
                voice.selectedSampleIndex = std::min(previousIndex, static_cast<int>(appState.sampleFiles.size()) - 1);
            }
        } else {
            voice.selectedSampleIndex = std::min(voice.selectedSampleIndex, static_cast<int>(appState.sampleFiles.size()) - 1);
            if (voice.selectedSampleIndex < 0) voice.selectedSampleIndex = 0;
        }

        if (voice.selectedSampleIndex >= 0 && voice.selectedSampleIndex < static_cast<int>(appState.sampleFiles.size())) {
            voice.selectedSampleName = appState.sampleFiles[voice.selectedSampleIndex];
            voice.selectedSamplePath = appState.sampleDirectory / voice.selectedSampleName;
            std::string error;
            if (!loadSampleMetadata(voice.selectedSamplePath, voice, error)) {
                voice.sampleStatus = error;
            } else {
                voice.sampleStatus.clear();
            }
        }
    }
}

std::filesystem::path ensureCustomWaveOnDisk(VoiceParams& voice) {
    ensureSampleDirectory();
    ensureCustomWaveInitialized(voice.customWave);
    if (normalizeCustomWaveSampleRate(voice.customWave, voice.freq)) {
        voice.customWaveDirty = true;
    }
    if (voice.customWaveExportPath.empty()) {
        voice.customWaveExportPath = appState.sampleDirectory / (voice.id + "_custom_wave.wav");
    }
    if (voice.customWaveDirty || !std::filesystem::exists(voice.customWaveExportPath)) {
        writeWav(voice.customWaveExportPath.string().c_str(), voice.customWave.samples, voice.customWave.sampleRate);
        voice.customWaveDirty = false;
    }
    return voice.customWaveExportPath;
}

std::string makePathRelativeToDslBase(const std::filesystem::path& absolute) {
    if (absolute.empty()) return {};
    std::error_code ec;
    auto relative = std::filesystem::relative(absolute, appState.dslBasePath, ec);
    if (ec) {
        return absolute.generic_string();
    }
    return relative.generic_string();
}

static int audioCallback(const void *input, void *output,
                         unsigned long frameCount,
                         const PaStreamCallbackTimeInfo* timeInfo,
                         PaStreamCallbackFlags statusFlags,
                         void *userData) {
    float *out = (float*)output;

    std::lock_guard<std::mutex> lock(sfxMutex);

    for (unsigned i = 0; i < frameCount; i++) {
        float sample = 0.0f;

        if (appState.audioEnabled) {
            if (appState.currentMode == MODE_REALTIME && appState.realtimeSfx) {
                sample = appState.realtimeSfx->process();
            } else if (appState.currentMode == MODE_DSL && appState.dslSfx && appState.dslPlaying) {
                sample = appState.dslSfx->process();
                if (appState.dslSfx->isDone()) {
                    appState.dslPlaying = false;
                }
            }
        }

        *out++ = sample * appState.globalGain;
    }
    return paContinue;
}

// ---- Helper Functions ----
const char* waveTypeNames[] = { "Square", "Sine", "Triangle", "Saw Up", "Saw Down", "Noise", "Custom", "Sample" };
const char* waveTypeEnums[] = { "W_SQUARE", "W_SINE", "W_TRIANGLE", "W_SAW_ASC", "W_SAW_DESC", "W_NOISE", "W_CUSTOM", "W_WAVETABLE" };
constexpr int kWaveTypeCount = static_cast<int>(sizeof(waveTypeNames) / sizeof(waveTypeNames[0]));
constexpr int kLfoWaveCount = 6;
const char* modTargetNames[] = { "Frequency", "Duty", "Amplitude", "Echo Delay", "Echo Decay", "Echo Mix", "Depth", "Rate" };
const char* modTargetEnums[] = { "MOD_FREQ", "MOD_DUTY", "MOD_AMP", "MOD_ECHO_DELAY", "MOD_ECHO_DECAY", "MOD_ECHO_MIX", "MOD_DEPTH", "MOD_RATE" };

// Target names for voice modulation
const char* voiceTargetNames[] = { "Frequency", "Duty", "Amplitude", "Echo Delay", "Echo Decay", "Echo Mix" };
int voiceTargetIndices[] = { 0, 1, 2, 3, 4, 5 }; // Indices into modTargetNames/Enums

// Target names for LFO modulation
const char* lfoTargetNames[] = { "Depth", "Rate" };
int lfoTargetIndices[] = { 6, 7 }; // Indices into modTargetNames/Enums

struct RangeSuggestion {
    float min;
    float max;
    float suggested;
};

RangeSuggestion getLfoDepthRange(int target, bool chainingToVoice) {
    RangeSuggestion range{0.0f, 100.0f, 1.0f};
    if (chainingToVoice) {
        switch (target) {
            case 0: range = {0.0f, 2000.0f, 20.0f}; break;   // Frequency
            case 1: range = {0.0f, 1.0f, 0.1f}; break;       // Duty
            case 2: range = {0.0f, 1.0f, 0.5f}; break;       // Amplitude
            case 3: range = {0.0f, 1.5f, 0.25f}; break;      // Echo delay
            case 4: range = {0.0f, 1.0f, 0.6f}; break;       // Echo decay
            case 5: range = {0.0f, 1.0f, 0.5f}; break;       // Echo mix
            default: break;
        }
    } else {
        switch (target) {
            case 6: range = {0.0f, 200.0f, 20.0f}; break;    // LFO depth
            case 7: range = {0.0f, 20.0f, 1.0f}; break;      // LFO rate
            default: break;
        }
    }
    if (range.min > range.max) std::swap(range.min, range.max);
    range.suggested = std::clamp(range.suggested, range.min, range.max);
    return range;
}

template <size_t N>
bool targetAllowed(int target, const int (&allowed)[N]) {
    for (size_t i = 0; i < N; ++i) {
        if (allowed[i] == target) {
            return true;
        }
    }
    return false;
}

void sanitizeLfoTargetAndDepth(LFOParams& lfo) {
    const bool chainingToVoice = (lfo.chainToIndex == -1);
    if (chainingToVoice) {
        if (!targetAllowed(lfo.target, voiceTargetIndices)) {
            lfo.target = voiceTargetIndices[0];
        }
    } else {
        if (!targetAllowed(lfo.target, lfoTargetIndices)) {
            lfo.target = lfoTargetIndices[0];
        }
    }

    RangeSuggestion range = getLfoDepthRange(lfo.target, chainingToVoice);
    if (lfo.depth < range.min || lfo.depth > range.max) {
        lfo.depth = range.suggested;
    }
    lfo.depth = std::clamp(lfo.depth, range.min, range.max);
}

float clampedLfoDepth(const LFOParams& lfo) {
    RangeSuggestion range = getLfoDepthRange(lfo.target, lfo.chainToIndex == -1);
    return std::clamp(lfo.depth, range.min, range.max);
}

RangeSuggestion getAdsrAmountRange(int target, bool chainingToVoice) {
    RangeSuggestion range{0.0f, 1.0f, 1.0f};
    if (chainingToVoice) {
        switch (target) {
            case 0: range = {0.0f, 2000.0f, 200.0f}; break;  // Frequency
            case 1: range = {0.0f, 1.0f, 0.1f}; break;       // Duty
            case 2: range = {0.0f, 1.0f, 1.0f}; break;       // Amplitude
            case 3: range = {0.0f, 1.5f, 0.25f}; break;      // Echo delay
            case 4: range = {0.0f, 1.0f, 0.6f}; break;       // Echo decay
            case 5: range = {0.0f, 1.0f, 0.5f}; break;       // Echo mix
            default: break;
        }
    } else {
        switch (target) {
            case 6: range = {0.0f, 200.0f, 20.0f}; break;    // LFO depth
            case 7: range = {0.0f, 20.0f, 1.0f}; break;      // LFO rate
            default: break;
        }
    }
    if (range.min > range.max) std::swap(range.min, range.max);
    range.suggested = std::clamp(range.suggested, range.min, range.max);
    return range;
}

void sanitizeAdsrTargetAndAmount(const VoiceParams& voice, ADSRParams& adsr) {
    const bool chainingToVoice = (adsr.chainToIndex == -1);
    if (chainingToVoice) {
        if (!targetAllowed(adsr.target, voiceTargetIndices)) {
            adsr.target = voiceTargetIndices[0];
        }
    } else {
        if (!targetAllowed(adsr.target, lfoTargetIndices)) {
            adsr.target = lfoTargetIndices[0];
        }
    }
    RangeSuggestion range = getAdsrAmountRange(adsr.target, chainingToVoice);
    if (adsr.amount < range.min || adsr.amount > range.max) {
        adsr.amount = range.suggested;
    }
    adsr.amount = std::clamp(adsr.amount, range.min, range.max);
}

void resetRealtimePatch() {
    appState.voices.clear();
    appState.selectedVoiceIndex = 0;
    appState.nextVoiceNumber = 1;

    std::string id = "v" + std::to_string(appState.nextVoiceNumber++);
    VoiceParams voice = makeDefaultVoice(id);
    ensureVoiceDefaults(voice);
    appState.voices.push_back(std::move(voice));
}

WaveType indexToWaveType(int index) {
    return static_cast<WaveType>(index);
}

ModTarget indexToModTarget(int index) {
    return static_cast<ModTarget>(index);
}

std::string getChainTarget(const VoiceParams& voice, int chainToIndex) {
    if (chainToIndex == -1) return voice.id; // Voice
    if (chainToIndex >= 0 && chainToIndex < static_cast<int>(voice.lfos.size())) {
        return voice.id + "." + voice.lfos[chainToIndex].name;
    }
    return voice.id;
}

void updateRealtimeAudio();

std::string currentTimestampString() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y%m%d_%H%M%S", &tm);
    return buffer;
}

void ensureExportDirectory() {
    std::filesystem::path dir("sfx-library");
    if (!std::filesystem::exists(dir)) {
        std::filesystem::create_directories(dir);
    }
}

std::string trimString(const std::string& input) {
    size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) start++;
    size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) end--;
    return input.substr(start, end - start);
}

std::string sanitizeFileStem(const std::string& input, const std::string& fallback) {
    std::string name = trimString(input);
    if (name.empty()) name = fallback;
    for (auto& ch : name) {
        if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            ch = '_';
        } else if (ch == ' ') {
            ch = '_';
        }
    }
    if (name == "." || name == "..") {
        name = fallback;
    }
    return name;
}

std::filesystem::path makeExportPath(const std::string& stem, const std::string& extension) {
    ensureExportDirectory();
    std::filesystem::path path = std::filesystem::path("sfx-library") / stem;
    if (!extension.empty()) {
        if (extension.front() == '.') {
            path.replace_extension(extension);
        } else {
            path.replace_extension("." + extension);
        }
    }
    return path;
}

std::vector<std::string> listDslTextFiles() {
    ensureExportDirectory();
    std::vector<std::string> files;
    for (const auto& entry : std::filesystem::directory_iterator("sfx-library")) {
        if (!entry.is_regular_file()) continue;
        auto ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
        if (ext == ".txt") {
            files.push_back(entry.path().filename().string());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

int nextSequentialDslIndex() {
    ensureExportDirectory();
    int maxIndex = 0;
    for (const auto& entry : std::filesystem::directory_iterator("sfx-library")) {
        if (!entry.is_regular_file()) continue;
        auto path = entry.path();
        auto ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
        if (ext != ".txt") continue;
        std::string stem = path.stem().string();
        if (stem.empty()) continue;
        bool allDigits = std::all_of(stem.begin(), stem.end(), [](unsigned char c){ return std::isdigit(c) != 0; });
        if (!allDigits) continue;
        try {
            int value = std::stoi(stem);
            if (value > maxIndex) maxIndex = value;
        } catch (...) {
            continue;
        }
    }
    return maxIndex + 1;
}

std::string formatSequentialStem(int index) {
    int width = std::max(5, static_cast<int>(std::to_string(index).size()));
    std::ostringstream oss;
    oss << std::setw(width) << std::setfill('0') << index;
    return oss.str();
}

std::filesystem::path ensureUniquePath(const std::filesystem::path& basePath) {
    if (!std::filesystem::exists(basePath)) {
        return basePath;
    }
    std::filesystem::path parent = basePath.parent_path();
    std::string stem = basePath.stem().string();
    std::string ext = basePath.extension().string();
    int counter = 1;
    std::filesystem::path candidate;
    do {
        std::ostringstream oss;
        oss << stem << "_" << counter;
        candidate = parent / (oss.str() + ext);
        counter++;
    } while (std::filesystem::exists(candidate));
    return candidate;
}

bool writeTextFile(const std::filesystem::path& path, const std::string& content, std::string& error) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = "Failed to write file: " + path.string();
        return false;
    }
    out.write(content.c_str(), content.size());
    if (!out) {
        error = "Failed while writing file: " + path.string();
        return false;
    }
    return true;
}

bool readTextFile(const std::filesystem::path& path, std::string& content, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "Failed to read file: " + path.string();
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (!in && !in.eof()) {
        error = "Failed while reading file: " + path.string();
        return false;
    }
    content = buffer.str();
    return true;
}

bool deleteFile(const std::filesystem::path& path, std::string& error) {
    if (!std::filesystem::exists(path)) {
        error = "File not found: " + path.string();
        return false;
    }
    std::error_code ec;
    std::filesystem::remove(path, ec);
    if (ec) {
        error = "Failed to delete file: " + path.string();
        return false;
    }
    return true;
}

// Preset management functions
bool savePreset(const std::string& presetName, const std::string& dslContent) {
    std::filesystem::path presetPath = appState.dslBasePath / "presets";

    // Create presets directory if it doesn't exist
    if (!std::filesystem::exists(presetPath)) {
        std::filesystem::create_directories(presetPath);
    }

    std::string filename = presetName + ".txt";
    std::filesystem::path fullPath = presetPath / filename;

    std::ofstream file(fullPath);
    if (!file.is_open()) {
        return false;
    }

    file << dslContent;
    file.close();
    return true;
}

std::vector<std::string> listPresets() {
    std::vector<std::string> presets;
    std::filesystem::path presetPath = appState.dslBasePath / "presets";

    if (!std::filesystem::exists(presetPath)) {
        return presets;
    }

    for (const auto& entry : std::filesystem::directory_iterator(presetPath)) {
        if (entry.path().extension() == ".txt") {
            presets.push_back(entry.path().stem().string());
        }
    }

    std::sort(presets.begin(), presets.end());
    return presets;
}

std::string loadPreset(const std::string& presetName) {
    std::filesystem::path fullPath = appState.dslBasePath / "presets" / (presetName + ".txt");

    std::ifstream file(fullPath);
    if (!file.is_open()) {
        return "";
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

void refreshImportFileList() {
    appState.importFiles = listDslTextFiles();
    if (appState.importFiles.empty()) {
        appState.selectedImportFile = 0;
    } else if (appState.selectedImportFile >= static_cast<int>(appState.importFiles.size())) {
        appState.selectedImportFile = static_cast<int>(appState.importFiles.size()) - 1;
    } else if (appState.selectedImportFile < 0) {
        appState.selectedImportFile = 0;
    }
}

void ensureDefaultWavFilename() {
    if (appState.wavExportFilename[0] == '\0') {
        auto stamp = currentTimestampString();
        std::snprintf(appState.wavExportFilename, sizeof(appState.wavExportFilename), "render_%s", stamp.c_str());
    }
}

std::string formatFloat(double value, int precision = 4) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(precision) << value;
    std::string str = oss.str();

    auto pos = str.find_last_not_of('0');
    if (pos != std::string::npos) {
        str.erase(pos + 1);
    } else {
        str = "0";
    }
    if (!str.empty() && str.back() == '.') {
        str.pop_back();
    }
    if (str.empty()) {
        str = "0";
    }
    return str;
}

bool SliderFloatWithInput(const char* label, float& value, float minValue, float maxValue,
                          const char* format, ImGuiSliderFlags flags) {
    bool modified = false;
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    float avail = ImGui::GetContentRegionAvail().x;
    float sliderWidth = std::max(100.0f, avail * 0.55f);
    ImGui::SetNextItemWidth(sliderWidth);
    float sliderValue = value;
    if (ImGui::SliderFloat("##Slider", &sliderValue, minValue, maxValue, format, flags)) {
        value = sliderValue;
        modified = true;
    }
    ImGui::SameLine();
    float inputWidth = std::clamp(avail - sliderWidth - ImGui::GetStyle().ItemInnerSpacing.x, 80.0f, 160.0f);
    ImGui::SetNextItemWidth(inputWidth);
    float inputValue = value;
    if (ImGui::InputFloat("##Input", &inputValue, 0.0f, 0.0f, format)) {
        inputValue = std::clamp(inputValue, minValue, maxValue);
        if (inputValue != value) {
            value = inputValue;
            modified = true;
        }
    }
    value = std::clamp(value, minValue, maxValue);
    ImGui::PopID();
    return modified;
}

bool SliderIntWithInput(const char* label, int& value, int minValue, int maxValue,
                        const char* format, ImGuiSliderFlags flags) {
    bool modified = false;
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    float avail = ImGui::GetContentRegionAvail().x;
    float sliderWidth = std::max(100.0f, avail * 0.55f);
    ImGui::SetNextItemWidth(sliderWidth);
    int sliderValue = value;
    if (ImGui::SliderInt("##Slider", &sliderValue, minValue, maxValue, format, flags)) {
        value = sliderValue;
        modified = true;
    }
    ImGui::SameLine();
    float inputWidth = std::clamp(avail - sliderWidth - ImGui::GetStyle().ItemInnerSpacing.x, 80.0f, 140.0f);
    ImGui::SetNextItemWidth(inputWidth);
    int inputValue = value;
    if (ImGui::InputInt("##Input", &inputValue)) {
        inputValue = std::clamp(inputValue, minValue, maxValue);
        if (inputValue != value) {
            value = inputValue;
            modified = true;
        }
    }
    value = std::clamp(value, minValue, maxValue);
    ImGui::PopID();
    return modified;
}

uint32_t maskForNoiseWidth(int width) {
    int clamped = std::clamp(width, 2, 31);
    if (clamped >= 31) return 0x7FFFFFFFu;
    return (1u << clamped) - 1u;
}

uint32_t clampNoiseValueToWidth(uint32_t value, int width) {
    uint32_t mask = maskForNoiseWidth(width);
    value &= mask;
    if (value == 0) value = 1u;
    return value;
}

uint32_t randomNoiseSeed() {
    static std::mt19937 rng(std::random_device{}());
    static std::uniform_int_distribution<uint32_t> dist(1u, 0xFFFFFFFFu);
    uint32_t value = dist(rng);
    if (value == 0) value = 1u;
    return value;
}

std::string encodeCustomWaveValues(const std::vector<float>& samples, int precision = 6) {
    std::ostringstream oss;
    for (size_t i = 0; i < samples.size(); ++i) {
        if (i != 0) oss << '|';
        oss << formatFloat(samples[i], precision);
    }
    return oss.str();
}

std::vector<float> decodeCustomWaveValues(const std::string& encoded) {
    std::vector<float> samples;
    std::stringstream ss(encoded);
    std::string token;
    while (std::getline(ss, token, '|')) {
        if (!token.empty()) {
            samples.push_back(std::stof(token));
        }
    }
    return samples;
}

std::string buildRealtimeDSLScript() {
    std::ostringstream oss;
    auto emit = [&](int timeMs, const std::string& command, const std::vector<std::string>& args) {
        oss << timeMs << ":" << command;
        for (const auto& arg : args) {
            oss << "," << arg;
        }
        oss << "\n";
    };

    constexpr int setupTimeMs = 0;
    int doneTimeMs = 0;
    bool emittedAnything = false;

    for (size_t voiceIndex = 0; voiceIndex < appState.voices.size(); ++voiceIndex) {
        auto& voice = appState.voices[voiceIndex];
        if (!voice.enabled) continue;

        emittedAnything = true;

        int voiceWaveIndex = std::clamp(voice.waveType, 0, kWaveTypeCount - 1);
        voice.waveType = voiceWaveIndex;

        std::string customSampleId;
        if (voiceWaveIndex == 6) {
            ensureCustomWaveInitialized(voice.customWave);
            if (normalizeCustomWaveSampleRate(voice.customWave, voice.freq)) {
                voice.customWaveDirty = true;
            }
            customSampleId = voice.id + "_custom";
            std::string packed = encodeCustomWaveValues(voice.customWave.samples);
            if (!packed.empty()) {
                emit(setupTimeMs, "define_sample", {
                    customSampleId,
                    std::to_string(voice.customWave.sampleRate),
                    packed
                });
            }
        }

        emit(setupTimeMs, "add_voice", {
            voice.id,
            waveTypeEnums[voiceWaveIndex],
            formatFloat(voice.freq),
            formatFloat(voice.amp)
        });

        if (voiceWaveIndex == 0) { // Square wave with duty control
            emit(setupTimeMs, "set_voice_param", {voice.id, "duty", formatFloat(voice.duty)});
        }
        else if (voiceWaveIndex == 5) { // Noise waveform parameters
            int widthBits = std::clamp(voice.noiseWidth, 2, 31);
            uint32_t seed = clampNoiseValueToWidth(voice.noiseSeed, widthBits);
            uint32_t taps = clampNoiseValueToWidth(voice.noiseTaps, widthBits);
            emit(setupTimeMs, "set_noise_params", {
                voice.id,
                std::to_string(seed),
                std::to_string(taps),
                std::to_string(widthBits)
            });
        }
        else if (voiceWaveIndex == 6) { // Custom waveform
            auto customPath = ensureCustomWaveOnDisk(voice);
            std::string relative = makePathRelativeToDslBase(customPath);
            if (!relative.empty()) {
                oss << "# sample_file " << voice.id << "=" << relative << "\n";
            }
            std::vector<std::string> args = {
                voice.id,
                "@" + customSampleId,
                formatFloat(voice.freq),
                std::to_string(0),
                std::to_string(std::max<int>(1, static_cast<int>(voice.customWave.samples.size())))
            };
            emit(setupTimeMs, "set_voice_sample", args);
        }
        else if (voiceWaveIndex == 7) { // Sample playback
            if (!voice.selectedSamplePath.empty()) {
                std::string relative = makePathRelativeToDslBase(voice.selectedSamplePath);
                if (!relative.empty()) {
                    clampSampleLoopBounds(voice);
                    std::vector<std::string> args = {
                        voice.id,
                        relative,
                        formatFloat(std::max(1.0, voice.sampleRootFrequency))
                    };
                    if (voice.sampleLoopEnabled) {
                        args.push_back(std::to_string(voice.sampleLoopStart));
                        args.push_back(std::to_string(voice.sampleLoopEnd));
                    }
                    emit(setupTimeMs, "set_voice_sample", args);
                }
            }
        }

        // LFOs with chaining (ensure parents emit before children)
        std::vector<bool> emittedLfo(voice.lfos.size(), false);
        std::function<void(int)> emitLfo = [&](int index) {
            if (index < 0 || index >= static_cast<int>(voice.lfos.size())) return;
            if (emittedLfo[index]) return;

            const auto& lfo = voice.lfos[index];
            if (lfo.chainToIndex >= 0) {
                emitLfo(lfo.chainToIndex);
            }

            emittedLfo[index] = true;
            if (!lfo.enabled) return;
            int lfoWaveIndex = std::clamp(lfo.waveType, 0, kLfoWaveCount - 1);
            voice.lfos[index].waveType = lfoWaveIndex;

            std::string target = getChainTarget(voice, lfo.chainToIndex);
            float duty = std::clamp(lfo.duty, 0.05f, 0.95f);
            emit(setupTimeMs, "add_lfo", {
                target,
                lfo.name,
                waveTypeEnums[lfoWaveIndex],
                formatFloat(lfo.rate),
                formatFloat(lfo.depth),
                lfo.bipolar ? "true" : "false",
                lfo.sampleHold ? "true" : "false",
                formatFloat(lfo.sampleHoldRate, 3),
                formatFloat(duty)
            });
            emit(setupTimeMs, "mod_target", {
                target,
                lfo.name,
                modTargetEnums[lfo.target]
            });
        };

        for (int i = 0; i < static_cast<int>(voice.lfos.size()); ++i) {
            emitLfo(i);
        }

        // ADSRs
        for (const auto& adsr : voice.adsrs) {
            if (!adsr.enabled) continue;
            std::string target = getChainTarget(voice, adsr.chainToIndex);
            emit(setupTimeMs, "add_adsr", {
                target,
                adsr.name,
                formatFloat(adsr.attack),
                formatFloat(adsr.decay),
                formatFloat(adsr.sustain),
                formatFloat(adsr.release),
                formatFloat(adsr.amount)
            });
            emit(setupTimeMs, "mod_target", {
                target,
                adsr.name,
                modTargetEnums[adsr.target]
            });

            int adsrTail = static_cast<int>((adsr.attack + adsr.decay + adsr.release) * 1000.0f) + 500;
            doneTimeMs = std::max(doneTimeMs, voice.waitMs + adsrTail);
        }

        // Echo per voice
        if (voice.echoEnabled) {
            emit(setupTimeMs, "add_echo", {
                voice.id,
                formatFloat(voice.echoSize),
                formatFloat(voice.echoDelay),
                std::to_string(voice.echoReps),
                formatFloat(voice.echoDecay),
                voice.echoCutoff ? "true" : "false"
            });
            doneTimeMs = std::max(doneTimeMs, voice.waitMs + 5000);
        }

        // Filter per voice
        if (voice.filterEnabled) {
            emit(setupTimeMs, "add_filter", {
                voice.id,
                formatFloat(voice.filterCutoff),
                formatFloat(voice.filterResonance)
            });
        }

        // Trigger note
        emit(std::max(0, voice.waitMs), "note_on", {voice.id, formatFloat(voice.freq)});

        // Track done time baseline
        doneTimeMs = std::max(doneTimeMs, voice.waitMs + 5000);
    }

    if (!emittedAnything) {
        // Ensure at least one default voice to avoid empty scripts
        emit(0, "add_voice", {"v1", "W_SQUARE", "440", "0.3"});
        emit(0, "note_on", {"v1", "440"});
        doneTimeMs = 5000;
    }

    oss << doneTimeMs << ":done\n";

    return oss.str();
}

void exportRealtimeStateToDSL() {
    std::string script = buildRealtimeDSLScript();
    std::strncpy(appState.dslText, script.c_str(), sizeof(appState.dslText) - 1);
    appState.dslText[sizeof(appState.dslText) - 1] = '\0';
    appState.dslErrors.clear();
    appState.dslPlaying = false;
    if (appState.realtimeActive) {
        appState.realtimeActive = false;
        updateRealtimeAudio();
    }
    appState.currentMode = MODE_DSL;
    appState.audioEnabled = false;
}

// Parse DSL and load into realtime voices
void loadDSLIntoRealtimeVoices(const std::string& dslText) {
    // Clear existing voices
    appState.voices.clear();

    // Parse DSL line by line
    std::stringstream ss(dslText);
    std::string line;

    // Store commands by voice ID for processing
    std::map<std::string, std::vector<Command>> voiceCommands;

    // Store custom wave definitions (sample_id -> {sampleRate, samples})
    std::map<std::string, std::pair<int, std::vector<float>>> customWaveDefinitions;

    while (std::getline(ss, line)) {
        if (line.empty()) continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line[0] == '#' || (line.size() > 1 && line[0] == '/' && line[1] == '/')) continue;

        try {
            Command cmd = parseCommand(line);

            // Handle define_sample separately
            if (cmd.name == "define_sample" && cmd.args.size() >= 3) {
                std::string sampleId = cmd.args[0];
                int sampleRate = std::stoi(cmd.args[1]);
                std::vector<float> samples = decodeCustomWaveValues(cmd.args[2]);
                customWaveDefinitions[sampleId] = {sampleRate, samples};
                continue;
            }

            // Extract voice ID from first argument for most commands
            if (!cmd.args.empty()) {
                std::string voiceId = cmd.args[0];
                // Remove any modulator path (e.g., "v1.lfo1" -> "v1")
                size_t dotPos = voiceId.find('.');
                if (dotPos != std::string::npos) {
                    voiceId = voiceId.substr(0, dotPos);
                }
                voiceCommands[voiceId].push_back(cmd);
            }
        } catch (const std::exception& e) {
            std::cerr << "Error parsing DSL line: " << line << " - " << e.what() << std::endl;
        }
    }

    // Process commands for each voice
    for (const auto& [voiceId, commands] : voiceCommands) {
        VoiceParams voice;
        voice.id = voiceId;
        voice.enabled = true;

        // Track LFOs and ADSRs
        std::map<std::string, int> lfoIndices;
        std::map<std::string, int> adsrIndices;

        for (const auto& cmd : commands) {
            try {
                if (cmd.name == "add_voice") {
                    // Parse: add_voice,voice_id,wave_type,freq,amp
                    if (cmd.args.size() > 1) {
                        std::string waveStr = cmd.args[1];
                        for (int i = 0; i < kWaveTypeCount; ++i) {
                            if (waveStr == waveTypeEnums[i]) {
                                voice.waveType = i;
                                break;
                            }
                        }
                    }
                    if (cmd.args.size() > 2) voice.freq = std::stof(cmd.args[2]);
                    if (cmd.args.size() > 3) voice.amp = std::stof(cmd.args[3]);
                }
                else if (cmd.name == "set_voice_param") {
                    // Parse: set_voice_param,voice_id,param,value
                    if (cmd.args.size() >= 3 && cmd.args[0] == voiceId) {
                        std::string param = cmd.args[1];
                        float value = std::stof(cmd.args[2]);
                        if (param == "duty") voice.duty = value;
                    }
                }
                else if (cmd.name == "add_filter") {
                    // Parse: add_filter,voice_id,cutoff,resonance
                    if (cmd.args[0] == voiceId) {
                        voice.filterEnabled = true;
                        if (cmd.args.size() > 1) voice.filterCutoff = std::stof(cmd.args[1]);
                        if (cmd.args.size() > 2) voice.filterResonance = std::stof(cmd.args[2]);
                    }
                }
                else if (cmd.name == "add_echo") {
                    // Parse: add_echo,voice_id,size,delay,reps,decay,cutoff
                    if (cmd.args[0] == voiceId) {
                        voice.echoEnabled = true;
                        if (cmd.args.size() > 1) voice.echoSize = std::stof(cmd.args[1]);
                        if (cmd.args.size() > 2) voice.echoDelay = std::stof(cmd.args[2]);
                        if (cmd.args.size() > 3) voice.echoReps = std::stoi(cmd.args[3]);
                        if (cmd.args.size() > 4) voice.echoDecay = std::stof(cmd.args[4]);
                        if (cmd.args.size() > 5) voice.echoCutoff = (cmd.args[5] == "true");
                    }
                }
                else if (cmd.name == "add_lfo") {
                    // Parse: add_lfo,target,lfo_id,wave_type,rate,depth,bipolar,sample_hold,sh_rate
                    if (cmd.args[0] == voiceId && cmd.args.size() >= 2) {
                        LFOParams lfo;
                        lfo.name = cmd.args[1];
                        lfo.enabled = true;
                        lfo.chainToIndex = -1;
                        lfo.target = 0; // MOD_FREQ default

                        if (cmd.args.size() > 2) {
                            for (int i = 0; i < kLfoWaveCount; ++i) {
                                if (cmd.args[2] == waveTypeEnums[i]) {
                                    lfo.waveType = i;
                                    break;
                                }
                            }
                        }
                        if (cmd.args.size() > 3) lfo.rate = std::stof(cmd.args[3]);
                        if (cmd.args.size() > 4) lfo.depth = std::stof(cmd.args[4]);
                        if (cmd.args.size() > 5) lfo.bipolar = (cmd.args[5] == "true");
                        if (cmd.args.size() > 6) lfo.sampleHold = (cmd.args[6] == "true");
                        if (cmd.args.size() > 7) lfo.sampleHoldRate = std::stof(cmd.args[7]);

                        lfoIndices[lfo.name] = voice.lfos.size();
                        voice.lfos.push_back(lfo);
                    }
                }
                else if (cmd.name == "add_adsr") {
                    // Parse: add_adsr,target,adsr_id,attack,decay,sustain,release,amount
                    if (cmd.args[0] == voiceId && cmd.args.size() >= 2) {
                        ADSRParams adsr;
                        adsr.name = cmd.args[1];
                        adsr.enabled = true;
                        adsr.chainToIndex = -1;
                        adsr.target = 2; // MOD_AMP default

                        if (cmd.args.size() > 2) adsr.attack = std::stof(cmd.args[2]);
                        if (cmd.args.size() > 3) adsr.decay = std::stof(cmd.args[3]);
                        if (cmd.args.size() > 4) adsr.sustain = std::stof(cmd.args[4]);
                        if (cmd.args.size() > 5) adsr.release = std::stof(cmd.args[5]);
                        if (cmd.args.size() > 6) adsr.amount = std::stof(cmd.args[6]);

                        adsrIndices[adsr.name] = voice.adsrs.size();
                        voice.adsrs.push_back(adsr);
                    }
                }
                else if (cmd.name == "mod_target") {
                    // Parse: mod_target,target,mod_id,target_type
                    if (cmd.args[0] == voiceId && cmd.args.size() >= 3) {
                        std::string modId = cmd.args[1];
                        std::string targetStr = cmd.args[2];

                        // Find target enum value
                        int targetVal = 0;
                        for (int i = 0; i < 10; ++i) {
                            if (targetStr == modTargetEnums[i]) {
                                targetVal = i;
                                break;
                            }
                        }

                        // Apply to LFO if it exists
                        if (lfoIndices.find(modId) != lfoIndices.end()) {
                            voice.lfos[lfoIndices[modId]].target = targetVal;
                        }
                        // Apply to ADSR if it exists
                        if (adsrIndices.find(modId) != adsrIndices.end()) {
                            voice.adsrs[adsrIndices[modId]].target = targetVal;
                        }
                    }
                }
                else if (cmd.name == "set_noise_params") {
                    // Parse: set_noise_params,voice_id,seed,taps,width
                    if (cmd.args[0] == voiceId && cmd.args.size() >= 4) {
                        voice.noiseSeed = parseUint32(cmd.args[1]);
                        voice.noiseTaps = parseUint32(cmd.args[2]);
                        voice.noiseWidth = std::stoi(cmd.args[3]);
                    }
                }
                else if (cmd.name == "set_voice_sample") {
                    // Parse: set_voice_sample,voice_id,path_or_ref,root_freq[,loop_start,loop_end]
                    if (cmd.args[0] == voiceId && cmd.args.size() >= 2) {
                        std::string pathOrRef = cmd.args[1];

                        // Check if it's a reference to a defined sample (starts with @)
                        if (!pathOrRef.empty() && pathOrRef[0] == '@') {
                            // Custom waveform reference
                            std::string sampleId = pathOrRef.substr(1); // Remove '@' prefix
                            auto it = customWaveDefinitions.find(sampleId);
                            if (it != customWaveDefinitions.end()) {
                                voice.customWave.sampleRate = it->second.first;
                                voice.customWave.samples = it->second.second;
                                voice.customWaveDirty = true;

                                // Parse frequency if provided
                                if (cmd.args.size() > 2) {
                                    voice.freq = std::stof(cmd.args[2]);
                                }
                            }
                        } else {
                            // Sample file path for W_SAMPLE
                            std::filesystem::path samplePath = appState.dslBasePath / pathOrRef;

                            // Try to find the sample in the sample directory
                            std::string sampleFilename = samplePath.filename().string();
                            auto it = std::find(appState.sampleFiles.begin(),
                                              appState.sampleFiles.end(),
                                              sampleFilename);

                            if (it != appState.sampleFiles.end()) {
                                voice.selectedSampleIndex = static_cast<int>(std::distance(appState.sampleFiles.begin(), it));
                                voice.selectedSampleName = sampleFilename;
                                voice.selectedSamplePath = appState.sampleDirectory / sampleFilename;
                            } else if (std::filesystem::exists(samplePath)) {
                                // Use the full path if file exists
                                voice.selectedSamplePath = samplePath;
                                voice.selectedSampleName = sampleFilename;
                                voice.selectedSampleIndex = -1;
                            }

                            // Parse root frequency
                            if (cmd.args.size() > 2) {
                                voice.sampleRootFrequency = std::stof(cmd.args[2]);
                            }

                            // Parse loop parameters
                            if (cmd.args.size() >= 5) {
                                voice.sampleLoopEnabled = true;
                                voice.sampleLoopStart = std::stoi(cmd.args[3]);
                                voice.sampleLoopEnd = std::stoi(cmd.args[4]);
                            }

                            // Load sample metadata
                            if (!voice.selectedSamplePath.empty()) {
                                std::string error;
                                loadSampleMetadata(voice.selectedSamplePath, voice, error);
                            }
                        }
                    }
                }
            } catch (const std::exception& e) {
                std::cerr << "Error processing command for voice " << voiceId << ": " << e.what() << std::endl;
            }
        }

        // Update LFO and ADSR numbering
        voice.nextLfoNumber = voice.lfos.size() + 1;
        voice.nextAdsrNumber = voice.adsrs.size() + 1;

        // Add voice to app state
        appState.voices.push_back(voice);
    }

    std::cout << "Loaded " << appState.voices.size() << " voices from DSL" << std::endl;
}

void addLFO(const VoiceParams& voice, const LFOParams& params) {
    if (!params.enabled) return;

    std::string target = getChainTarget(voice, params.chainToIndex);
    float duty = std::clamp(params.duty, 0.05f, 0.95f);
    int waveIndex = std::clamp(params.waveType, 0, kLfoWaveCount - 1);
    float rate = std::max(params.rate, 0.0001f);
    float depth = clampedLfoDepth(params);

    Command addLfo;
    addLfo.time = 0;
    addLfo.name = "add_lfo";
    addLfo.args = {target, params.name, waveTypeEnums[waveIndex],
                   std::to_string(rate), std::to_string(depth),
                   params.bipolar ? "true" : "false",
                   params.sampleHold ? "true" : "false",
                   std::to_string(params.sampleHoldRate),
                   std::to_string(duty)};
    appState.realtimeSfx->processCommand(addLfo);

    Command modTarget;
    modTarget.time = 0;
   modTarget.name = "mod_target";
    modTarget.args = {target, params.name, modTargetEnums[params.target]};
    appState.realtimeSfx->processCommand(modTarget);
}

void addADSR(const VoiceParams& voice, const ADSRParams& params) {
    if (!params.enabled) return;

    std::string target = getChainTarget(voice, params.chainToIndex);

    Command addAdsr;
    addAdsr.time = 0;
    addAdsr.name = "add_adsr";
    addAdsr.args = {target, params.name, std::to_string(params.attack),
                   std::to_string(params.decay), std::to_string(params.sustain),
                   std::to_string(params.release), std::to_string(params.amount)};
    appState.realtimeSfx->processCommand(addAdsr);

    Command adsrModTarget;
    adsrModTarget.time = 0;
    adsrModTarget.name = "mod_target";
    adsrModTarget.args = {target, params.name, modTargetEnums[params.target]};
    appState.realtimeSfx->processCommand(adsrModTarget);
}

void updateRealtimeAudio() {
    std::lock_guard<std::mutex> lock(sfxMutex);

    if (!appState.realtimeActive) {
        appState.audioEnabled = false;
        appState.realtimeSfx.reset();
        appState.realtimeStatus.clear();
        return;
    }

    appState.realtimeStatus.clear();
    bool success = true;

    try {
        if (appState.voices.empty()) {
            addVoiceConfig();
        }
        for (auto& voice : appState.voices) {
            ensureVoiceDefaults(voice);
        }

        appState.realtimeSfx = std::make_unique<SfxInstance>();
        appState.realtimeSfx->globalVolume = appState.globalGain;
        appState.realtimeSfx->setSampleBasePath(appState.sampleDirectory);

        int maxScheduledMs = 0;
        bool anyVoiceAdded = false;

        for (auto& voice : appState.voices) {
            if (!voice.enabled) continue;
            anyVoiceAdded = true;

            int voiceWaveIndex = std::clamp(voice.waveType, 0, kWaveTypeCount - 1);

            Command addVoice;
            addVoice.time = 0;
            addVoice.name = "add_voice";
            addVoice.args = {voice.id, waveTypeEnums[voiceWaveIndex],
                             std::to_string(voice.freq), std::to_string(voice.amp)};
            appState.realtimeSfx->processCommand(addVoice);

            if (voiceWaveIndex == 0) {
                Command setDuty;
                setDuty.time = 0;
                setDuty.name = "set_voice_param";
                setDuty.args = {voice.id, "duty", std::to_string(voice.duty)};
                appState.realtimeSfx->processCommand(setDuty);
            } else if (voiceWaveIndex == 5) {
                Command noiseParams;
                noiseParams.time = 0;
                noiseParams.name = "set_noise_params";
                int widthBits = std::clamp(voice.noiseWidth, 2, 31);
                uint32_t seed = clampNoiseValueToWidth(voice.noiseSeed, widthBits);
                uint32_t taps = clampNoiseValueToWidth(voice.noiseTaps, widthBits);
                noiseParams.args = {
                    voice.id,
                    std::to_string(seed),
                    std::to_string(taps),
                    std::to_string(widthBits)
                };
                appState.realtimeSfx->processCommand(noiseParams);
            } else if (voiceWaveIndex == 6) {
                ensureCustomWaveInitialized(voice.customWave);
                if (normalizeCustomWaveSampleRate(voice.customWave, voice.freq)) {
                    voice.customWaveDirty = true;
                }
                try {
                    appState.realtimeSfx->setVoiceCustomWave(
                        voice.id,
                        voice.customWave.samples,
                        voice.customWave.sampleRate,
                        voice.freq);
                } catch (const std::exception& e) {
                    appState.realtimeStatus += "Custom wave error for " + voice.id + ": " + e.what() + "\n";
                    success = false;
                }
            } else if (voiceWaveIndex == 7) {
                if (!voice.selectedSamplePath.empty()) {
                    try {
                        clampSampleLoopBounds(voice);
                        appState.realtimeSfx->setVoiceSampleFromFile(
                            voice.id,
                            voice.selectedSamplePath,
                            std::max(1.0, voice.sampleRootFrequency),
                            voice.sampleLoopEnabled ? voice.sampleLoopStart : -1,
                            voice.sampleLoopEnabled ? voice.sampleLoopEnd : -1);
                    } catch (const std::exception& e) {
                        appState.realtimeStatus += "Sample load error for " + voice.id + ": " + e.what() + "\n";
                        success = false;
                    }
                } else {
                    appState.realtimeStatus += "Voice " + voice.id + " is set to sample mode but has no sample selected.\n";
                    success = false;
                }
            }

            if (!success) {
                break;
            }

            // Add LFOs with dependency ordering
            std::vector<bool> addedLfo(voice.lfos.size(), false);
            std::function<void(int)> addLfoRecursive = [&](int index) {
                if (index < 0 || index >= static_cast<int>(voice.lfos.size())) return;
                if (addedLfo[index]) return;
                const auto& lfo = voice.lfos[index];
                if (lfo.chainToIndex >= 0) {
                    addLfoRecursive(lfo.chainToIndex);
                }
                addedLfo[index] = true;
                addLFO(voice, lfo);
            };
            for (int i = 0; i < static_cast<int>(voice.lfos.size()); ++i) {
                addLfoRecursive(i);
            }

            // Add ADSRs
            for (const auto& adsr : voice.adsrs) {
                addADSR(voice, adsr);
            }

            // Echo
            if (voice.echoEnabled) {
                Command addEcho;
                addEcho.time = 0;
                addEcho.name = "add_echo";
                addEcho.args = {voice.id,
                                std::to_string(voice.echoSize),
                                std::to_string(voice.echoDelay),
                                std::to_string(voice.echoReps),
                                std::to_string(voice.echoDecay),
                                voice.echoCutoff ? "true" : "false"};
                appState.realtimeSfx->processCommand(addEcho);
            }

            // Filter
            if (voice.filterEnabled) {
                Command addFilt;
                addFilt.time = 0;
                addFilt.name = "add_filter";
                addFilt.args = {voice.id, std::to_string(voice.filterCutoff), std::to_string(voice.filterResonance)};
                appState.realtimeSfx->processCommand(addFilt);
            }

            // Note on
            Command noteOn;
            noteOn.time = std::max(0, voice.waitMs);
            noteOn.name = "note_on";
            noteOn.args = {voice.id, std::to_string(voice.freq)};

            if (voice.waitMs <= 0) {
                appState.realtimeSfx->processCommand(noteOn);
            } else {
                appState.realtimeSfx->commands[voice.waitMs].push_back(noteOn);
                appState.realtimeSfx->lastCommandMs = std::max(appState.realtimeSfx->lastCommandMs, voice.waitMs);
                maxScheduledMs = std::max(maxScheduledMs, voice.waitMs);
            }
        }

        if (!anyVoiceAdded) {
            appState.realtimeStatus = "No active voices to render.";
            success = false;
        } else if (maxScheduledMs > 0) {
            appState.realtimeSfx->lastCommandMs = std::max(appState.realtimeSfx->lastCommandMs, maxScheduledMs);
        }
    } catch (const std::exception& e) {
        appState.realtimeStatus = std::string("Audio setup failed: ") + e.what();
        success = false;
    }

    if (success) {
        appState.audioEnabled = true;
        if (appState.realtimeStatus.empty()) {
            appState.realtimeStatus = "Running";
        }
    } else {
        appState.audioEnabled = false;
        appState.realtimeActive = false;
        appState.realtimeSfx.reset();
    }
}

void playDSL() {
    std::lock_guard<std::mutex> lock(sfxMutex);

    try {
        appState.dslSfx = std::make_unique<SfxInstance>(appState.dslText, appState.dslBasePath);
        appState.dslPlaying = true;
        appState.audioEnabled = true;
        appState.dslErrors.clear();
    } catch (const std::exception& e) {
        appState.dslErrors = "Error: " + std::string(e.what());
        appState.dslPlaying = false;
    }
}

void stopDSL() {
    std::lock_guard<std::mutex> lock(sfxMutex);
    appState.dslPlaying = false;
    appState.audioEnabled = false;
    appState.dslSfx.reset();
}

// ---- Main ----
int main() {
    // Init PortAudio
    Pa_Initialize();
    PaStream* stream;
    Pa_OpenDefaultStream(&stream, 0, 1, paFloat32, SAMPLE_RATE,
                         FRAMES_PER_BUFFER, audioCallback, nullptr);
    Pa_StartStream(stream);

    // Initialize default voices and assets
    resetRealtimePatch();
    refreshImportFileList();
    refreshSampleFileList();
    for (auto& voice : appState.voices) {
        ensureCustomWaveInitialized(voice.customWave);
    }
    ensureDefaultWavFilename();

    // Init GLFW + ImGui
    glfwInit();
    GLFWwindow* window = glfwCreateWindow(1800, 1000, "SFX Library - Dual Mode Interface", nullptr, nullptr);
    glfwMakeContextCurrent(window);
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");

    // Main loop
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // Mode selector
        ImGui::Begin("Mode Selection");
        if (ImGui::RadioButton("Real-time Mode", appState.currentMode == MODE_REALTIME)) {
            appState.currentMode = MODE_REALTIME;
            appState.audioEnabled = false; // Stop any current audio
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("DSL Mode", appState.currentMode == MODE_DSL)) {
            appState.currentMode = MODE_DSL;
            appState.audioEnabled = false; // Stop any current audio
        }

        ImGui::Separator();
        SliderFloatWithInput("Global Gain", appState.globalGain, 0.0f, 1.0f, "%.3f", 0);
        ImGui::Text("Audio: %s", appState.audioEnabled ? "ON" : "OFF");
        ImGui::End();

        // Real-time mode interface
        if (appState.currentMode == MODE_REALTIME) {
            bool paramsChanged = false;
            int voiceToRemove = -1;

            ImGui::Begin("Real-time Synthesis Control", nullptr, ImGuiWindowFlags_AlwaysAutoResize);

            ImGui::Text("Audio Control");
            ImGui::Separator();
            if (!appState.realtimeActive) {
                if (ImGui::Button("Start Audio", ImVec2(180, 40))) {
                    appState.realtimeActive = true;
                    updateRealtimeAudio();
                }
            } else {
                if (ImGui::Button("Stop Audio", ImVec2(180, 40))) {
                    appState.realtimeActive = false;
                    updateRealtimeAudio();
                }
            }
            ImGui::SameLine();
            ImGui::Text("State: %s", appState.realtimeActive ? "Playing" : "Stopped");
            if (!appState.realtimeStatus.empty()) {
                ImGui::TextWrapped("Status: %s", appState.realtimeStatus.c_str());
            }

            ImGui::Separator();
            if (ImGui::Button("Add Voice", ImVec2(120, 0))) {
                VoiceParams& newVoice = addVoiceConfig();
                ensureCustomWaveInitialized(newVoice.customWave);
                appState.selectedVoiceIndex = static_cast<int>(appState.voices.size()) - 1;
                refreshSampleFileList();
                paramsChanged = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset Patch", ImVec2(120, 0))) {
                resetRealtimePatch();
                refreshSampleFileList();
                for (auto& voice : appState.voices) {
                    ensureCustomWaveInitialized(voice.customWave);
                }
                paramsChanged = true;
            }

            ImGui::Separator();

            if (ImGui::BeginTabBar("VoiceTabs", ImGuiTabBarFlags_Reorderable)) {
                for (int i = 0; i < static_cast<int>(appState.voices.size()); ++i) {
                    auto& voice = appState.voices[i];
                    std::string label = voice.id;
                    if (!voice.enabled) label += " (muted)";
                    if (ImGui::BeginTabItem(label.c_str())) {
                        appState.selectedVoiceIndex = i;
                        ImGui::PushID(i);

                        bool voiceModified = false;

                        if (ImGui::Checkbox("Enable Voice", &voice.enabled)) {
                            voiceModified = true;
                        }
                        ImGui::SameLine();
                        if (appState.voices.size() > 1) {
                            if (ImGui::Button("Remove Voice")) {
                                voiceToRemove = i;
                            }
                        }

                        int waitMs = voice.waitMs;
                        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
                        bool waitChanged = ImGui::DragInt("Wait (ms)", &waitMs, 1.0f, 0, 60000, "%d", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetFontSize() * 5.0f));
                        waitChanged |= ImGui::InputInt("##WaitInput", &waitMs);
                        if (waitChanged) {
                            waitMs = std::clamp(waitMs, 0, 60000);
                            if (voice.waitMs != waitMs) {
                                voice.waitMs = waitMs;
                                voiceModified = true;
                            }
                        }

                        float previousFreq = voice.freq;
                        float maxFreq = (voice.waveType == 5) ? 30000.0f : 8000.0f;
                        voice.freq = std::clamp(voice.freq, 20.0f, maxFreq);
                        if (SliderFloatWithInput("Frequency", voice.freq, 20.0f, maxFreq, "%.1f Hz", 0)) {
                            voiceModified = true;
                        }
                        if (voice.waveType == 6 && voice.freq != previousFreq) {
                            voice.customWaveDirty = true;
                        }

                        if (SliderFloatWithInput("Amplitude", voice.amp, 0.0f, 1.0f, "%.3f", 0)) {
                            voiceModified = true;
                        }

                        int waveIndex = voice.waveType;
                        if (ImGui::Combo("Wave Type", &waveIndex, waveTypeNames, kWaveTypeCount)) {
                            voice.waveType = waveIndex;
                            if (voice.waveType == 5) {
                                voice.freq = std::clamp(voice.freq, 20.0f, 30000.0f);
                                voice.noiseWidth = std::clamp(voice.noiseWidth, 2, 31);
                                voice.noiseSeed = clampNoiseValueToWidth(voice.noiseSeed, voice.noiseWidth);
                                voice.noiseTaps = clampNoiseValueToWidth(voice.noiseTaps, voice.noiseWidth);
                            } else {
                                voice.freq = std::clamp(voice.freq, 20.0f, 8000.0f);
                            }
                            voiceModified = true;
                        }

                        if (voice.waveType == 0) {
                            if (SliderFloatWithInput("Duty Cycle", voice.duty, 0.1f, 0.9f, "%.3f", 0)) {
                                voiceModified = true;
                            }
                        } else if (voice.waveType == 5) {
                            ImGui::Spacing();
                            ImGui::Text("Noise Configuration");
                            uint32_t seedValue = voice.noiseSeed;
                            ImGui::SetNextItemWidth(200.0f);
                            if (ImGui::InputScalar("Seed", ImGuiDataType_U32, &seedValue, nullptr, nullptr, "%u")) {
                                uint32_t clamped = clampNoiseValueToWidth(seedValue, voice.noiseWidth);
                                if (voice.noiseSeed != clamped) {
                                    voice.noiseSeed = clamped;
                                    voiceModified = true;
                                }
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Randomize##NoiseSeed")) {
                                voice.noiseSeed = clampNoiseValueToWidth(randomNoiseSeed(), voice.noiseWidth);
                                voiceModified = true;
                            }

                            uint32_t tapsValue = voice.noiseTaps;
                            ImGui::SetNextItemWidth(200.0f);
                            if (ImGui::InputScalar("Taps", ImGuiDataType_U32, &tapsValue, nullptr, nullptr, "%u")) {
                                uint32_t clamped = clampNoiseValueToWidth(tapsValue, voice.noiseWidth);
                                if (voice.noiseTaps != clamped) {
                                    voice.noiseTaps = clamped;
                                    voiceModified = true;
                                }
                            }
                            ImGui::SameLine();
                            ImGui::TextDisabled("Hex 0x%X", voice.noiseTaps);

                            int widthBits = std::clamp(voice.noiseWidth, 2, 31);
                            if (SliderIntWithInput("Width (bits)", widthBits, 2, 31, "%d", ImGuiSliderFlags_AlwaysClamp)) {
                                if (voice.noiseWidth != widthBits) {
                                    voice.noiseWidth = widthBits;
                                    voice.noiseSeed = clampNoiseValueToWidth(voice.noiseSeed, voice.noiseWidth);
                                    voice.noiseTaps = clampNoiseValueToWidth(voice.noiseTaps, voice.noiseWidth);
                                    voiceModified = true;
                                }
                            }
                            ImGui::TextDisabled("Seed/taps are masked to %d bits.", voice.noiseWidth);
                        } else if (voice.waveType == 6) {
                            ImGui::Spacing();
                            ImGui::Text("Custom Waveform");
                            bool customChanged = drawCustomWaveEditor("CustomWaveCanvas", voice.customWave, voice.freq, voice.customWaveDirty);
                            if (customChanged) {
                                voiceModified = true;
                            }
                            ImGui::TextDisabled("Left click to draw. Right click to reset.");
                        } else if (voice.waveType == 7) {
                            if (ImGui::Button("Refresh Samples")) {
                                refreshSampleFileList();
                            }
                            if (appState.sampleFiles.empty()) {
                                ImGui::TextDisabled("No .wav files found in %s", appState.sampleDirectory.string().c_str());
                            } else {
                                std::vector<const char*> sampleItems;
                                sampleItems.reserve(appState.sampleFiles.size());
                                for (const auto& name : appState.sampleFiles) {
                                    sampleItems.push_back(name.c_str());
                                }
                                voice.selectedSampleIndex = std::clamp(voice.selectedSampleIndex, -1, static_cast<int>(sampleItems.size()) - 1);
                                if (ImGui::Combo("Sample File", &voice.selectedSampleIndex, sampleItems.data(), static_cast<int>(sampleItems.size()))) {
                                    if (voice.selectedSampleIndex >= 0) {
                                        voice.selectedSampleName = appState.sampleFiles[voice.selectedSampleIndex];
                                        voice.selectedSamplePath = appState.sampleDirectory / voice.selectedSampleName;
                                        std::string error;
                                        if (!loadSampleMetadata(voice.selectedSamplePath, voice, error)) {
                                            voice.sampleStatus = error;
                                        } else {
                                            voice.sampleStatus.clear();
                                        }
                                        voiceModified = true;
                                    }
                                }
                                  float rootFreq = static_cast<float>(voice.sampleRootFrequency);
                                  if (SliderFloatWithInput("Root Frequency", rootFreq, 1.0f, 20000.0f, "%.1f Hz", 0)) {
                                      voice.sampleRootFrequency = std::clamp(static_cast<double>(rootFreq), 1.0, 20000.0);
                                      voiceModified = true;
                                  }
                                if (!voice.sampleStatus.empty()) {
                                    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", voice.sampleStatus.c_str());
                                }
                                if (voice.sampleFrameCount > 0) {
                                    ImGui::TextDisabled("Length: %.2f s (%d samples @ %d Hz)",
                                                        static_cast<float>(voice.sampleDurationSeconds),
                                                        voice.sampleFrameCount,
                                                        voice.sampleSampleRate);
                                    if (ImGui::Checkbox("Loop Enabled", &voice.sampleLoopEnabled)) {
                                        voiceModified = true;
                                    }
                                    if (voice.sampleLoopEnabled) {
                                        int loopStartMin = 0;
                                        int loopStartMax = std::max(voice.sampleFrameCount - 1, 0);
                                        if (SliderIntWithInput("Loop Start", voice.sampleLoopStart, loopStartMin, loopStartMax, "%d", ImGuiSliderFlags_AlwaysClamp)) {
                                            clampSampleLoopBounds(voice);
                                            voiceModified = true;
                                        }
                                        int loopEndMin = 1;
                                        int loopEndMax = std::max(voice.sampleFrameCount, 1);
                                        if (SliderIntWithInput("Loop End", voice.sampleLoopEnd, loopEndMin, loopEndMax, "%d", ImGuiSliderFlags_AlwaysClamp)) {
                                            clampSampleLoopBounds(voice);
                                            voiceModified = true;
                                        }
                                    }
                                }
                                if (voice.selectedSampleIndex >= 0) {
                                    ImGui::TextDisabled("Using %s", voice.selectedSamplePath.filename().string().c_str());
                                }
                            }
                        }

                        ImGui::Separator();
                        ImGui::Text("Echo");
                        if (ImGui::Checkbox("Enable Echo", &voice.echoEnabled)) {
                            voiceModified = true;
                        }
                        if (voice.echoEnabled) {
                            if (SliderFloatWithInput("Size", voice.echoSize, 0.1f, 0.9f, "%.3f", 0)) voiceModified = true;
                            if (SliderFloatWithInput("Delay", voice.echoDelay, 0.05f, 1.0f, "%.3f", 0)) voiceModified = true;
                            if (SliderIntWithInput("Repeats", voice.echoReps, 1, 12, "%d", ImGuiSliderFlags_AlwaysClamp)) voiceModified = true;
                            if (SliderFloatWithInput("Decay", voice.echoDecay, 0.1f, 1.0f, "%.3f", 0)) voiceModified = true;
                            if (ImGui::Checkbox("Cutoff Low", &voice.echoCutoff)) voiceModified = true;
                        }

                        ImGui::Separator();
                        ImGui::Text("Filter");
                        if (ImGui::Checkbox("Enable Filter", &voice.filterEnabled)) {
                            voiceModified = true;
                        }

                        if (voice.filterEnabled) {
                            // Use regular slider with logarithmic flag for smooth control
                            ImGui::SetNextItemWidth(250.0f);
                            if (ImGui::SliderFloat("Cutoff (Hz)", &voice.filterCutoff, 20.0f, 20000.0f, "%.0f Hz", ImGuiSliderFlags_Logarithmic)) {
                                voice.filterCutoff = std::clamp(voice.filterCutoff, 20.0f, 20000.0f);
                                voiceModified = true;
                            }

                            ImGui::SetNextItemWidth(250.0f);
                            if (SliderFloatWithInput("Resonance", voice.filterResonance, 0.0f, 0.99f, "%.2f", 0)) {
                                voiceModified = true;
                            }
                            ImGui::TextDisabled("Higher resonance = more pronounced peak at cutoff");
                        }

                        ImGui::Separator();
                        ImGui::Text("LFOs");
                        if (ImGui::Button("Add LFO")) {
                            addNewLFO(voice);
                            sanitizeLfoTargetAndDepth(voice.lfos.back());
                            voiceModified = true;
                        }
                        for (int l = 0; l < static_cast<int>(voice.lfos.size()); ++l) {
                            auto& lfo = voice.lfos[l];
                            ImGui::PushID(l);
                            ImGui::Separator();
                            bool enabledChanged = ImGui::Checkbox("Enabled", &lfo.enabled);
                            if (enabledChanged) {
                                if (lfo.enabled) {
                                    sanitizeLfoTargetAndDepth(lfo);
                                }
                                voiceModified = true;
                            }
                            ImGui::SameLine();
                            ImGui::Text("%s", lfo.name.c_str());
                            ImGui::SameLine();
                            if (voice.lfos.size() > 1 && ImGui::Button("Remove")) {
                                removeLFO(voice, l);
                                voiceModified = true;
                                ImGui::PopID();
                                --l;
                                continue;
                            }

                            std::vector<const char*> chainTargets;
                            chainTargets.push_back("Voice");
                            for (int j = 0; j < static_cast<int>(voice.lfos.size()); ++j) {
                                if (j == l) continue;
                                chainTargets.push_back(voice.lfos[j].name.c_str());
                            }
                            int currentChain = lfo.chainToIndex + 1;
                            if (lfo.chainToIndex >= 0 && lfo.chainToIndex >= l) {
                                currentChain++;
                            }
                            if (ImGui::Combo("Chains To", &currentChain, chainTargets.data(), static_cast<int>(chainTargets.size()))) {
                                int adjusted = currentChain - 1;
                                if (adjusted >= l) adjusted--;
                                lfo.chainToIndex = adjusted;
                                sanitizeLfoTargetAndDepth(lfo);
                                voiceModified = true;
                            }

                            int lfoWaveIndex = std::clamp(lfo.waveType, 0, kLfoWaveCount - 1);
                            if (ImGui::Combo("Wave", &lfoWaveIndex, waveTypeNames, kLfoWaveCount)) {
                                lfo.waveType = lfoWaveIndex;
                                voiceModified = true;
                            }

                            if (SliderFloatWithInput("Rate (Hz)", lfo.rate, 0.01f, 40.0f, "%.3f", 0)) {
                                lfo.rate = std::max(lfo.rate, 0.0001f);
                                voiceModified = true;
                            }

                            RangeSuggestion depthRange = getLfoDepthRange(lfo.target, lfo.chainToIndex == -1);
                            if (SliderFloatWithInput("Depth", lfo.depth, depthRange.min, depthRange.max, "%.3f", 0)) {
                                lfo.depth = std::clamp(lfo.depth, depthRange.min, depthRange.max);
                                voiceModified = true;
                            }

                            if (lfo.waveType == 0) {
                                if (SliderFloatWithInput("Duty", lfo.duty, 0.05f, 0.95f, "%.3f", 0)) {
                                    voiceModified = true;
                                }
                            }

                            if (ImGui::Checkbox("Bipolar", &lfo.bipolar)) voiceModified = true;
                            if (ImGui::Checkbox("Sample & Hold", &lfo.sampleHold)) voiceModified = true;
                            if (lfo.sampleHold) {
                                if (SliderFloatWithInput("Resample (s)", lfo.sampleHoldRate, 0.001f, 3.0f, "%.3f", 0)) {
                                    voiceModified = true;
                                }
                            }

                            if (lfo.chainToIndex == -1) {
                                int displayTarget = 0;
                                for (int t = 0; t < 6; ++t) {
                                    if (voiceTargetIndices[t] == lfo.target) {
                                        displayTarget = t;
                                        break;
                                    }
                                }
                                if (ImGui::Combo("Target", &displayTarget, voiceTargetNames, 6)) {
                                    lfo.target = voiceTargetIndices[displayTarget];
                                    sanitizeLfoTargetAndDepth(lfo);
                                    voiceModified = true;
                                }
                            } else {
                                int displayTarget = 0;
                                for (int t = 0; t < 2; ++t) {
                                    if (lfoTargetIndices[t] == lfo.target) {
                                        displayTarget = t;
                                        break;
                                    }
                                }
                                if (ImGui::Combo("Target", &displayTarget, lfoTargetNames, 2)) {
                                    lfo.target = lfoTargetIndices[displayTarget];
                                    sanitizeLfoTargetAndDepth(lfo);
                                    voiceModified = true;
                                }
                            }

                            ImGui::PopID();
                        }

                        ImGui::Separator();
                        ImGui::Text("ADSR Envelopes");
                        if (ImGui::Button("Add ADSR")) {
                            addNewADSR(voice);
                            sanitizeAdsrTargetAndAmount(voice, voice.adsrs.back());
                            voiceModified = true;
                        }
                        for (int a = 0; a < static_cast<int>(voice.adsrs.size()); ++a) {
                            auto& adsr = voice.adsrs[a];
                            ImGui::PushID(1000 + a);
                            ImGui::Separator();
                            if (ImGui::Checkbox("Enabled", &adsr.enabled)) {
                                voiceModified = true;
                            }
                            ImGui::SameLine();
                            ImGui::Text("%s", adsr.name.c_str());
                            ImGui::SameLine();
                            if (voice.adsrs.size() > 1 && ImGui::Button("Remove")) {
                                removeADSR(voice, a);
                                voiceModified = true;
                                ImGui::PopID();
                                --a;
                                continue;
                            }
                            if (SliderFloatWithInput("Attack", adsr.attack, 0.001f, 4.0f, "%.3f s", 0)) voiceModified = true;
                            if (SliderFloatWithInput("Decay", adsr.decay, 0.001f, 4.0f, "%.3f s", 0)) voiceModified = true;
                            if (SliderFloatWithInput("Sustain", adsr.sustain, 0.0f, 1.0f, "%.3f", 0)) voiceModified = true;
                            if (SliderFloatWithInput("Release", adsr.release, 0.001f, 6.0f, "%.3f s", 0)) voiceModified = true;

                            std::vector<const char*> adsrChains;
                            adsrChains.push_back("Voice");
                            for (const auto& lfo : voice.lfos) {
                                adsrChains.push_back(lfo.name.c_str());
                            }
                            int adsrChain = adsr.chainToIndex + 1;
                            if (ImGui::Combo("Chains To", &adsrChain, adsrChains.data(), static_cast<int>(adsrChains.size()))) {
                                adsr.chainToIndex = adsrChain - 1;
                                sanitizeAdsrTargetAndAmount(voice, adsr);
                                voiceModified = true;
                            }

                            const bool chainingToVoice = (adsr.chainToIndex == -1);
                            if (chainingToVoice) {
                                int displayTarget = 0;
                                for (int t = 0; t < 6; ++t) {
                                    if (voiceTargetIndices[t] == adsr.target) {
                                        displayTarget = t;
                                        break;
                                    }
                                }
                                if (ImGui::Combo("Target", &displayTarget, voiceTargetNames, 6)) {
                                    adsr.target = voiceTargetIndices[displayTarget];
                                    sanitizeAdsrTargetAndAmount(voice, adsr);
                                    voiceModified = true;
                                }
                            } else {
                                int displayTarget = 0;
                                for (int t = 0; t < 2; ++t) {
                                    if (lfoTargetIndices[t] == adsr.target) {
                                        displayTarget = t;
                                        break;
                                    }
                                }
                                if (ImGui::Combo("Target", &displayTarget, lfoTargetNames, 2)) {
                                    adsr.target = lfoTargetIndices[displayTarget];
                                    sanitizeAdsrTargetAndAmount(voice, adsr);
                                    voiceModified = true;
                                }
                            }

                            RangeSuggestion amountRange = getAdsrAmountRange(adsr.target, chainingToVoice);
                            if (SliderFloatWithInput("Amount", adsr.amount, amountRange.min, amountRange.max, "%.3f", 0)) {
                                adsr.amount = std::clamp(adsr.amount, amountRange.min, amountRange.max);
                                voiceModified = true;
                            }

                            ImGui::PopID();
                        }

                        if (voiceModified) {
                            paramsChanged = true;
                        }

                        ImGui::PopID();
                        ImGui::EndTabItem();
                    }
                }
                ImGui::EndTabBar();
            }

            if (voiceToRemove >= 0) {
                removeVoice(static_cast<size_t>(voiceToRemove));
                refreshSampleFileList();
                paramsChanged = true;
            }

            ImGui::Separator();
            ImGui::Text("Presets");

            static char realtimePresetNameBuffer[128] = "";
            ImGui::SetNextItemWidth(200.0f);
            ImGui::InputText("##RealtimePresetName", realtimePresetNameBuffer, sizeof(realtimePresetNameBuffer));
            ImGui::SameLine();

            if (ImGui::Button("Save Preset")) {
                if (strlen(realtimePresetNameBuffer) > 0) {
                    std::string exported = buildRealtimeDSLScript();
                    if (savePreset(realtimePresetNameBuffer, exported)) {
                        std::cout << "Saved preset: " << realtimePresetNameBuffer << std::endl;
                    } else {
                        std::cerr << "Failed to save preset!" << std::endl;
                    }
                }
            }

            ImGui::SameLine();
            if (ImGui::Button("Load Preset")) {
                ImGui::OpenPopup("LoadRealtimePresetPopup");
            }

            // Preset selection popup
            if (ImGui::BeginPopup("LoadRealtimePresetPopup")) {
                ImGui::Text("Select Preset:");
                ImGui::Separator();

                auto presets = listPresets();
                if (presets.empty()) {
                    ImGui::TextDisabled("No presets found");
                } else {
                    for (const auto& preset : presets) {
                        if (ImGui::Selectable(preset.c_str())) {
                            std::string content = loadPreset(preset);
                            if (!content.empty()) {
                                // Stop current audio
                                appState.realtimeActive = false;
                                updateRealtimeAudio();

                                // Parse DSL and populate realtime voices
                                loadDSLIntoRealtimeVoices(content);

                                // Also load into DSL text for reference
                                size_t copyLen = std::min(content.size(), sizeof(appState.dslText) - 1);
                                std::memcpy(appState.dslText, content.c_str(), copyLen);
                                appState.dslText[copyLen] = '\0';

                                // Update preset name in the text field
                                std::strncpy(realtimePresetNameBuffer, preset.c_str(), sizeof(realtimePresetNameBuffer) - 1);
                                realtimePresetNameBuffer[sizeof(realtimePresetNameBuffer) - 1] = '\0';

                                // Restart audio with loaded preset
                                appState.realtimeActive = true;
                                updateRealtimeAudio();

                                std::cout << "Loaded preset: " << preset << " into Real-time Mode" << std::endl;
                            }
                        }
                    }
                }
                ImGui::EndPopup();
            }

            ImGui::Separator();
            if (ImGui::Button("Send Current Patch to DSL", ImVec2(260, 35))) {
                exportRealtimeStateToDSL();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Copies current real-time setup into the DSL editor.");
            ImGui::Separator();
            ImGui::TextDisabled("Tips: Layer voices for chords or drums. Use wait offsets for staggered entries and envelopes for dynamics.");

            ImGui::End();

            if (paramsChanged && appState.realtimeActive) {
                updateRealtimeAudio();
            }
        } else if (appState.currentMode == MODE_DSL) {
            ImGui::Begin("DSL Editor");

            ImGui::Text("Playback: %s", appState.dslPlaying ? "Playing" : "Stopped");
            ImGui::SameLine();
            ImGui::Text("Audio: %s", appState.audioEnabled ? "ON" : "OFF");

            if (!appState.dslErrors.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", appState.dslErrors.c_str());
            } else if (!appState.dslStatus.empty()) {
                ImGui::TextDisabled("%s", appState.dslStatus.c_str());
            }

            ImGui::Spacing();
            ImVec2 editorSize = ImVec2(ImGui::GetContentRegionAvail().x, 360.0f);
            if (editorSize.x < 600.0f) editorSize.x = 600.0f;
            if (editorSize.y < 240.0f) editorSize.y = 240.0f;
            ImGui::InputTextMultiline("##dsl_text", appState.dslText, IM_ARRAYSIZE(appState.dslText),
                                      editorSize, ImGuiInputTextFlags_AllowTabInput);

            if (appState.dslPlaying) {
                if (ImGui::Button("Stop DSL", ImVec2(120, 35))) {
                    stopDSL();
                    appState.dslStatus = "Playback stopped.";
                }
            } else {
                if (ImGui::Button("Play DSL", ImVec2(120, 35))) {
                    playDSL();
                    if (appState.dslPlaying) {
                        appState.dslStatus = "Playing current script.";
                        appState.dslErrors.clear();
                    }
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Refresh Scripts", ImVec2(150, 35))) {
                refreshImportFileList();
            }

            ImGui::Separator();

            if (!appState.importFiles.empty()) {
                std::vector<const char*> scriptItems;
                scriptItems.reserve(appState.importFiles.size());
                for (const auto& item : appState.importFiles) {
                    scriptItems.push_back(item.c_str());
                }

                appState.selectedImportFile = std::clamp(
                    appState.selectedImportFile, 0, static_cast<int>(scriptItems.size()) - 1);

                ImGui::Combo("Existing Scripts", &appState.selectedImportFile,
                             scriptItems.data(), static_cast<int>(scriptItems.size()));

                if (ImGui::Button("Load Selected", ImVec2(140, 30))) {
                    const auto path = appState.dslBasePath / appState.importFiles[appState.selectedImportFile];
                    std::string content;
                    std::string error;
                    if (readTextFile(path, content, error)) {
                        const std::size_t maxLen = sizeof(appState.dslText) - 1;
                        const std::size_t copyLen = std::min(content.size(), maxLen);
                        std::memcpy(appState.dslText, content.data(), copyLen);
                        appState.dslText[copyLen] = '\0';
                        if (content.size() > maxLen) {
                            appState.dslErrors = "Loaded file truncated to fit editor buffer.";
                        } else {
                            appState.dslErrors.clear();
                        }
                        appState.dslStatus = "Loaded " + makePathRelativeToDslBase(path);
                        std::snprintf(appState.dslExportName, sizeof(appState.dslExportName), "%s",
                                      path.stem().string().c_str());
                    } else {
                        appState.dslErrors = error;
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("Delete Selected", ImVec2(150, 30))) {
                    const auto path = appState.dslBasePath / appState.importFiles[appState.selectedImportFile];
                    std::string error;
                    if (deleteFile(path, error)) {
                        appState.dslStatus = "Deleted " + makePathRelativeToDslBase(path);
                        appState.dslErrors.clear();
                        refreshImportFileList();
                    } else {
                        appState.dslErrors = error;
                    }
                }
            } else {
                ImGui::TextDisabled("No DSL scripts found in %s", appState.dslBasePath.string().c_str());
            }

            ImGui::Separator();
            ImGui::InputText("Export Name", appState.dslExportName, IM_ARRAYSIZE(appState.dslExportName));
            ImGui::SameLine();
            if (ImGui::Button("Save DSL Script", ImVec2(150, 30))) {
                const std::string fallback = formatSequentialStem(nextSequentialDslIndex());
                const std::string stem = sanitizeFileStem(appState.dslExportName, fallback);
                std::string adjustedStem = stem;
                if (adjustedStem.empty()) {
                    adjustedStem = fallback;
                }
                const auto path = makeExportPath(adjustedStem, "txt");
                std::string error;
                if (writeTextFile(path, appState.dslText, error)) {
                    appState.dslStatus = "Saved " + makePathRelativeToDslBase(path);
                    appState.dslErrors.clear();
                    std::snprintf(appState.dslExportName, sizeof(appState.dslExportName), "%s", adjustedStem.c_str());
                    refreshImportFileList();
                } else {
                    appState.dslErrors = error;
                }
            }

            ImGui::Separator();
            ImGui::Text("Render WAV");
            ImGui::SetNextItemWidth(250);
            ImGui::InputText("Base Name", appState.wavExportFilename, sizeof(appState.wavExportFilename));
            ImGui::SameLine();
            if (ImGui::Button("Export WAV")) {
                ensureDefaultWavFilename();
                std::string fallback = "render_" + currentTimestampString();
                auto basePath = makeExportPath(sanitizeFileStem(appState.wavExportFilename, fallback), "");
                std::string base = basePath.string();
                try {
                    ensureExportDirectory();
                    SfxInstance exporter(std::string(appState.dslText), appState.dslBasePath);
                    exporter.toFile(base);
                    appState.dslStatus = "Rendered WAV to " + base + ".wav";
                    appState.dslErrors.clear();
                } catch (const std::exception& e) {
                    appState.dslErrors = std::string("Error: ") + e.what();
                }
            }

            ImGui::End();
        }

        ImGui::Render();
        int display_w = 0;
        int display_h = 0;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.07f, 0.07f, 0.07f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    {
        std::lock_guard<std::mutex> lock(sfxMutex);
        appState.audioEnabled = false;
        appState.realtimeActive = false;
        appState.realtimeSfx.reset();
        appState.dslPlaying = false;
        appState.dslSfx.reset();
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();

    Pa_StopStream(stream);
    Pa_CloseStream(stream);
    Pa_Terminate();

    return 0;
}
