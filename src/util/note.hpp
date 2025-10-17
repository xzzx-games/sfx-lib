#pragma once
#include <string>
#include <cmath>
#include <cctype>
#include <unordered_map>

inline double noteToFreq(const std::string& note) {
    static const std::unordered_map<char, int> baseSemis = {
        {'C', -9}, {'D', -7}, {'E', -5},
        {'F', -4}, {'G', -2}, {'A', 0}, {'B', 2}
    };

    if (note.empty()) return 440.0;

    char letter = std::toupper(note[0]);
    int semis = baseSemis.at(letter);

    size_t i = 1;
    if (i < note.size() && (note[i] == '#' || note[i] == 'b')) {
        if (note[i] == '#') semis += 1;
        else semis -= 1;
        i++;
    }

    int octave = 4;
    if (i < note.size()) {
        octave = std::stoi(note.substr(i));
    }

    int n = semis + (octave - 4) * 12;
    return 440.0 * std::pow(2.0, n / 12.0);
}

inline double addSemitones(double freq, int semitones) {
    return freq * std::pow(2.0, semitones / 12.0);
}