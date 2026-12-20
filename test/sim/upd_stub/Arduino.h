// LDFU simulator: the Arduino calls of the updater session code, on the
// virtual time of the world.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>

uint32_t millis();
void     delay(uint32_t ms);
long     random(long lo, long hi);

using std::min;
using std::max;
