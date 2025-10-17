#pragma once
#include <vector>
#define _USE_MATH_DEFINES
#include <cmath>
#include <math.h>

inline std::vector<float> makeSineTable(int size = 512) {
    std::vector<float> table(size);
    for (int i = 0; i < size; i++) {
        table[i] = std::sin(2.0 * M_PI * i / size);
    }
    return table;
}