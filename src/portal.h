#pragma once
#include "profile.h"

namespace xm::portal {
// The provisioning service owns the radio until tick returns false.
void load(Profile &profile);
bool open(Profile &profile);
bool tick(uint32_t ms, uint8_t keys);
bool render(uint16_t *pixels);
} // namespace xm::portal
