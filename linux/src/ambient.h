#pragma once
#include "ambient_look.h"
#include <stdint.h>
#include <stdbool.h>

struct AmbientFrame {
    float values[AMB_FIELDS];
    bool active, depth, needsDepth;
    int32_t x, y;
};
