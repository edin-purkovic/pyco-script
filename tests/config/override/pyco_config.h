#pragma once
// config/override/pyco_config.h - an embedding program's own copy of pyco_config.h, as the override check builds
// against it (config/override_check.cpp). A real copy defines every constant the library's copy defines; this one also
// defines a marker the library's copy lacks, so the check can tell which copy pyco.h included.

#include <stdint.h>

namespace pyco
{
    constexpr uint32_t _CONFIG_OVERRIDE_MARKER = 7;
} // namespace pyco
